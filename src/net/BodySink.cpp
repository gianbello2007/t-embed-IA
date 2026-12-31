#include <SD.h>
#include <esp_heap_caps.h>

#include "core/Psram.h"
#include "hardware/SpiBus.h"
#include "net/HttpsClient.h"

namespace {
constexpr char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr size_t kFileChunk = 3072;  // multiple of 3: no carry between chunks

// Decodes one UTF-8 character; invalid input returns 0xFFFD and advances 1.
uint32_t decodeUtf8(const char* text, size_t length, size_t& index) {
  const uint8_t lead = static_cast<uint8_t>(text[index]);
  if (lead < 0x80) {
    ++index;
    return lead;
  }
  uint8_t extra = 0;
  uint32_t code = 0;
  uint32_t minimum = 0;
  if ((lead & 0xE0) == 0xC0) {
    extra = 1;
    code = lead & 0x1F;
    minimum = 0x80;
  } else if ((lead & 0xF0) == 0xE0) {
    extra = 2;
    code = lead & 0x0F;
    minimum = 0x800;
  } else if ((lead & 0xF8) == 0xF0) {
    extra = 3;
    code = lead & 0x07;
    minimum = 0x10000;
  } else {
    ++index;
    return 0xFFFD;
  }
  if (index + extra >= length) {
    ++index;
    return 0xFFFD;
  }
  for (uint8_t i = 1; i <= extra; ++i) {
    const uint8_t next = static_cast<uint8_t>(text[index + i]);
    if ((next & 0xC0) != 0x80) {
      ++index;
      return 0xFFFD;
    }
    code = (code << 6) | (next & 0x3F);
  }
  if (code < minimum || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
    ++index;
    return 0xFFFD;
  }
  index += extra + 1;
  return code;
}

class BusGuard {
 public:
  explicit BusGuard(SpiBus* bus) : bus_(bus) {
    if (bus_ != nullptr) bus_->lock();
  }
  ~BusGuard() {
    if (bus_ != nullptr) bus_->unlock();
  }

 private:
  SpiBus* bus_;
};
}  // namespace

void BodySink::jsonString(const char* text, size_t length) {
  char out[160];
  size_t used = 0;
  out[used++] = '"';
  size_t index = 0;
  while (index < length) {
    if (used > sizeof(out) - 8) {
      write(out, used);
      used = 0;
    }
    const uint8_t c = static_cast<uint8_t>(text[index]);
    if (c == '"' || c == '\\') {
      out[used++] = '\\';
      out[used++] = static_cast<char>(c);
      ++index;
    } else if (c < 0x20) {
      out[used++] = '\\';
      switch (c) {
        case '\n':
          out[used++] = 'n';
          break;
        case '\r':
          out[used++] = 'r';
          break;
        case '\t':
          out[used++] = 't';
          break;
        case '\b':
          out[used++] = 'b';
          break;
        case '\f':
          out[used++] = 'f';
          break;
        default:
          used += snprintf(out + used, 6, "u%04x", c);
          break;
      }
      ++index;
    } else if (c < 0x80) {
      out[used++] = static_cast<char>(c);
      ++index;
    } else {
      const size_t start = index;
      const uint32_t code = decodeUtf8(text, length, index);
      const bool replaced = code == 0xFFFD && index - start == 1;
      if (replaced) {
        memcpy(out + used, "\xEF\xBF\xBD", 3);
        used += 3;
      } else {
        memcpy(out + used, text + start, index - start);
        used += index - start;
      }
    }
  }
  out[used++] = '"';
  write(out, used);
}

void BodySink::base64Chunk(const uint8_t* data, size_t length, bool final) {
  char out[256];
  size_t used = 0;
  auto emit = [&](const uint8_t* b) {
    out[used++] = kBase64[b[0] >> 2];
    out[used++] = kBase64[((b[0] & 0x03) << 4) | (b[1] >> 4)];
    out[used++] = kBase64[((b[1] & 0x0F) << 2) | (b[2] >> 6)];
    out[used++] = kBase64[b[2] & 0x3F];
    if (used > sizeof(out) - 4) {
      write(out, used);
      used = 0;
    }
  };
  size_t index = 0;
  while (carryLength_ > 0 && carryLength_ < 3 && index < length) carry_[carryLength_++] = data[index++];
  if (carryLength_ == 3) {
    emit(carry_);
    carryLength_ = 0;
  }
  for (; index + 3 <= length; index += 3) emit(data + index);
  while (index < length) carry_[carryLength_++] = data[index++];
  if (final && carryLength_ > 0) {
    uint8_t last[3] = {carry_[0], carryLength_ > 1 ? carry_[1] : static_cast<uint8_t>(0), 0};
    out[used++] = kBase64[last[0] >> 2];
    out[used++] = kBase64[((last[0] & 0x03) << 4) | (last[1] >> 4)];
    out[used++] = carryLength_ > 1 ? kBase64[(last[1] & 0x0F) << 2] : '=';
    out[used++] = '=';
    carryLength_ = 0;
  }
  if (used > 0) write(out, used);
}

void BodySink::base64(const uint8_t* data, size_t length) {
  if (counting()) {
    write(nullptr, 4 * ((length + 2) / 3));
    return;
  }
  carryLength_ = 0;
  base64Chunk(data, length, true);
}

void BodySink::base64File(const char* path, size_t expectedSize) {
  if (counting()) {
    write(nullptr, 4 * ((expectedSize + 2) / 3));
    return;
  }
  if (failed_) return;
  File file;
  {
    BusGuard guard(bus_);
    file = SD.open(path, FILE_READ);
  }
  if (!file) {
    fail("não foi possível abrir o anexo");
    return;
  }
  uint8_t* buffer = static_cast<uint8_t*>(psramAlloc(kFileChunk));
  if (buffer == nullptr) {
    fail("sem memória para o anexo");
    BusGuard guard(bus_);
    file.close();
    return;
  }
  carryLength_ = 0;
  size_t total = 0;
  while (!failed_) {
    int n;
    {
      BusGuard guard(bus_);
      n = file.read(buffer, kFileChunk);
    }
    if (n <= 0) break;
    total += static_cast<size_t>(n);
    if (total > expectedSize) break;
    base64Chunk(buffer, static_cast<size_t>(n), false);
  }
  base64Chunk(nullptr, 0, true);
  heap_caps_free(buffer);
  {
    BusGuard guard(bus_);
    file.close();
  }
  if (total != expectedSize) fail("o anexo mudou durante o envio");
}

void BodySink::jsonFile(const char* path, size_t expectedSize) {
  if (failed_) return;
  File file;
  {
    BusGuard guard(bus_);
    file = SD.open(path, FILE_READ);
  }
  if (!file) {
    fail("não foi possível abrir o anexo");
    return;
  }
  char* text = static_cast<char*>(psramAlloc(expectedSize + 1));
  if (text == nullptr) {
    fail("sem memória para o anexo");
    BusGuard guard(bus_);
    file.close();
    return;
  }
  size_t total = 0;
  while (total < expectedSize) {
    int n;
    {
      BusGuard guard(bus_);
      n = file.read(reinterpret_cast<uint8_t*>(text) + total, min<size_t>(4096, expectedSize - total));
    }
    if (n <= 0) break;
    total += static_cast<size_t>(n);
  }
  {
    BusGuard guard(bus_);
    file.close();
  }
  if (total != expectedSize) {
    heap_caps_free(text);
    fail("o anexo mudou durante o envio");
    return;
  }
  jsonString(text, total);
  heap_caps_free(text);
}
