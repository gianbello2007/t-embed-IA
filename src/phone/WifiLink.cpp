#include "phone/WifiLink.h"

#include <errno.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <fcntl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>

namespace phone {

constexpr size_t WifiLink::kRecord;
namespace {

constexpr uint32_t kWriteTimeoutMs = 8000;
constexpr uint32_t kMemoryNeeded = 60 * 1024;

bool nonBlocking(int fd) { return fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK) == 0; }

}  // namespace

void WifiLink::nonce(uint8_t out[12], uint8_t direction, uint32_t counter) {
  memset(out, 0, 12);
  out[0] = direction;
  for (int i = 0; i < 4; ++i) out[8 + i] = static_cast<uint8_t>(counter >> (8 * i));
}

bool WifiLink::offer(const uint8_t ip[4], WifiOffer& out, const char*& why) {
  close();
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < kMemoryNeeded) {
    why = "Pouca memória para o Wi-Fi rápido.";
    return false;
  }
  // The AES engine reads and writes internal memory directly.
  constexpr size_t kSize = 2 + kRecord + kTag;
  in_ = static_cast<uint8_t*>(heap_caps_malloc(kSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  out_ = static_cast<uint8_t*>(heap_caps_malloc(kSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  plain_ = static_cast<uint8_t*>(heap_caps_malloc(kRecord, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  listener_ = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in address;
  memset(&address, 0, sizeof(address));
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  address.sin_port = 0;  // any free one
  socklen_t length = sizeof(address);
  if (in_ == nullptr || out_ == nullptr || plain_ == nullptr || listener_ < 0 ||
      bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || listen(listener_, 1) != 0 ||
      getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &length) != 0 || !nonBlocking(listener_)) {
    why = "Não deu para abrir a conexão pelo Wi-Fi.";
    close();
    return false;
  }
  memcpy(out.ip, ip, 4);
  out.port = ntohs(address.sin_port);
  for (size_t i = 0; i < sizeof(out.key); i += 4) {
    const uint32_t r = esp_random();
    memcpy(out.key + i, &r, 4);
  }
  mbedtls_gcm_init(&gcm_);
  keyed_ = true;
  if (mbedtls_gcm_setkey(&gcm_, MBEDTLS_CIPHER_ID_AES, out.key, 256) != 0) {
    why = "Não deu para proteger a conexão pelo Wi-Fi.";
    close();
    return false;
  }
  sent_ = received_ = 0;
  inUsed_ = plainSize_ = plainAt_ = 0;
  offeredAt_ = millis();
  return true;
}

bool WifiLink::poll() {
  if (listener_ < 0) return false;
  const int fd = accept(listener_, nullptr, nullptr);
  if (fd < 0) {
    if (millis() - offeredAt_ > kOfferMs) close();
    return false;
  }
  stopListening();
  int on = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
  if (!nonBlocking(fd)) {
    ::close(fd);
    close();
    return false;
  }
  socket_ = fd;
  return true;
}

size_t WifiLink::read(uint8_t* out, size_t size) {
  if (socket_ < 0) return 0;
  if (plainAt_ == plainSize_) {
    for (;;) {
      const size_t length = inUsed_ < 2 ? 0 : in_[0] | in_[1] << 8;
      if (inUsed_ >= 2 && (length <= kTag || length > kRecord + kTag)) {
        close();
        return 0;
      }
      const size_t want = inUsed_ < 2 ? 2 : 2 + length;
      if (inUsed_ == want && want > 2) break;
      const int got = recv(socket_, in_ + inUsed_, want - inUsed_, 0);
      if (got == 0 || (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) close();
      if (got <= 0) return 0;
      inUsed_ += static_cast<size_t>(got);
    }
    const size_t length = inUsed_ - 2 - kTag;
    uint8_t iv[12];
    nonce(iv, kFromPhone, received_++);
    if (mbedtls_gcm_auth_decrypt(&gcm_, length, iv, sizeof(iv), nullptr, 0, in_ + 2 + length, kTag, in_ + 2, plain_) !=
        0) {
      close();  // not the phone that got the key
      return 0;
    }
    inUsed_ = 0;
    plainSize_ = length;
    plainAt_ = 0;
  }
  const size_t n = min(size, plainSize_ - plainAt_);
  memcpy(out, plain_ + plainAt_, n);
  plainAt_ += n;
  return n;
}

bool WifiLink::sendAll(const uint8_t* data, size_t size) {
  const uint32_t started = millis();
  while (size > 0) {
    const int n = send(socket_, data, size, 0);
    if (n > 0) {
      data += n;
      size -= static_cast<size_t>(n);
      continue;
    }
    if ((errno != EAGAIN && errno != EWOULDBLOCK && errno != ENOMEM) || millis() - started > kWriteTimeoutMs) return false;
    vTaskDelay(1);
  }
  return true;
}

bool WifiLink::write(const uint8_t* data, size_t size) {
  while (size > 0) {
    if (socket_ < 0) return false;
    const size_t n = min(size, kRecord);
    uint8_t iv[12];
    nonce(iv, kFromBoard, sent_++);
    // The frame may be in PSRAM: the engine works on a copy.
    memcpy(out_ + 2, data, n);
    out_[0] = static_cast<uint8_t>(n + kTag);
    out_[1] = static_cast<uint8_t>((n + kTag) >> 8);
    if (mbedtls_gcm_crypt_and_tag(&gcm_, MBEDTLS_GCM_ENCRYPT, n, iv, sizeof(iv), nullptr, 0, out_ + 2, out_ + 2, kTag,
                                  out_ + 2 + n) != 0 ||
        !sendAll(out_, 2 + n + kTag)) {
      close();
      return false;
    }
    data += n;
    size -= n;
  }
  return true;
}

void WifiLink::stopListening() {
  if (listener_ >= 0) ::close(listener_);
  listener_ = -1;
}

void WifiLink::close() {
  stopListening();
  if (socket_ >= 0) ::close(socket_);
  socket_ = -1;
  if (keyed_) mbedtls_gcm_free(&gcm_);  // wipes the key
  keyed_ = false;
  heap_caps_free(in_);
  heap_caps_free(out_);
  heap_caps_free(plain_);
  in_ = out_ = plain_ = nullptr;
}

}  // namespace phone
