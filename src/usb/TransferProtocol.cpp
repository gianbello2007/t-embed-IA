#include "usb/TransferProtocol.h"

#include <stdio.h>
#include <string.h>

namespace xfer {

namespace {
constexpr uint8_t kMagic0 = 0xA5;
constexpr uint8_t kMagic1 = 0x5A;

uint32_t crcTable[256];
bool crcReady = false;

void buildTable() {
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t c = i;
    for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    crcTable[i] = c;
  }
  crcReady = true;
}
}  // namespace

uint32_t crc32(const uint8_t* data, size_t length, uint32_t crc) {
  if (!crcReady) buildTable();
  uint32_t c = ~crc;
  for (size_t i = 0; i < length; ++i) c = crcTable[(c ^ data[i]) & 0xFF] ^ (c >> 8);
  return ~c;
}

void put16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}

void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}

uint16_t get16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t get32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

size_t encode(Type type, uint32_t seq, const uint8_t* payload, size_t length, uint8_t* out) {
  if (length > kMaxPayload) length = kMaxPayload;
  out[0] = kMagic0;
  out[1] = kMagic1;
  out[2] = static_cast<uint8_t>(type);
  put32(out + 3, seq);
  put16(out + 7, static_cast<uint16_t>(length));
  if (length > 0) memcpy(out + kHeaderSize, payload, length);
  const uint32_t crc = crc32(out + 2, kHeaderSize - 2 + length);
  put32(out + kHeaderSize + length, crc);
  return kHeaderSize + length + 4;
}

// ------------------------------------------------------------------ Decoder

void Decoder::drop(size_t count) {
  if (count >= used_) {
    used_ = 0;
    return;
  }
  memmove(frame_, frame_ + count, used_ - count);
  used_ -= count;
}

bool Decoder::scan() {
  for (;;) {
    size_t start = 0;
    while (start < used_ && !(frame_[start] == kMagic0 && (start + 1 == used_ || frame_[start + 1] == kMagic1))) {
      ++start;
    }
    drop(start);
    if (used_ < kHeaderSize) return false;
    const size_t length = get16(frame_ + 7);
    const size_t limit = type() == Type::kTaskData && maxPayload_ < kMaxTaskPayload ? kMaxTaskPayload : maxPayload_;
    if (length > limit) {
      ++bad_;
      drop(1);
      continue;
    }
    const size_t total = kHeaderSize + length + 4;
    if (used_ < total) return false;
    if (crc32(frame_ + 2, kHeaderSize - 2 + length) == get32(frame_ + kHeaderSize + length)) {
      ready_ = total;
      return true;
    }
    ++bad_;
    drop(1);  // the next frame may start inside these bytes
  }
}

bool Decoder::next() {
  if (ready_ > 0) {
    drop(ready_);
    ready_ = 0;
  }
  return scan();
}

bool Decoder::feed(uint8_t byte) {
  if (ready_ > 0) {
    drop(ready_);
    ready_ = 0;
  }
  if (used_ == sizeof(frame_)) drop(1);  // cannot happen with a valid length check; stay safe
  frame_[used_++] = byte;
  return scan();
}

// ------------------------------------------------------------------ Sender

void Sender::begin(Io& io, const char* deviceName) {
  io_ = &io;
  deviceName_.assign(deviceName);
  reset();
}

void Sender::reset() {
  state_ = State::kIdle;
  name_.clear();
  savedName_.clear();
  id_ = size_ = block_ = confirmed_ = crc_ = blockCrc_ = 0;
  blockLength_ = 0;
  retries_ = 0;
  retriesTotal_ = 0;
  error_[0] = '\0';
}

bool Sender::active() const {
  return state_ == State::kWaitingReceiver || state_ == State::kOffered || state_ == State::kSending ||
         state_ == State::kEnding;
}

void Sender::send(Type type, uint32_t seq, const uint8_t* payload, size_t length) {
  const size_t n = encode(type, seq, payload, length, frame_);
  io_->write(frame_, n);
}

void Sender::fail(const char* why) {
  snprintf(error_, sizeof(error_), "%s", why);
  state_ = State::kFailed;
  uint8_t payload[4 + 48];
  put32(payload, id_);
  const size_t reason = strnlen(why, 48);
  memcpy(payload + 4, why, reason);
  send(Type::kCancel, 0, payload, 4 + reason);
}

bool Sender::start(const char* name, uint32_t size, uint32_t id, Type offer) {
  if (io_ == nullptr || active()) return false;
  reset();
  offer_ = offer;
  name_.assign(name);
  if (name_.size() > 200) name_.resize(200);
  size_ = size;
  id_ = id;
  state_ = State::kWaitingReceiver;
  // A receiver that said hello in the last seconds is still listening.
  if (receiverSeen_ && io_->now() - lastHelloAt_ < 3000) sendOffer();
  return true;
}

void Sender::cancel(const char* reason) {
  if (!active()) return;
  uint8_t payload[4 + 48];
  put32(payload, id_);
  const size_t length = strnlen(reason, 48);
  memcpy(payload + 4, reason, length);
  send(Type::kCancel, 0, payload, 4 + length);
  snprintf(error_, sizeof(error_), "%s", reason);
  state_ = State::kCancelled;
}

void Sender::sendOffer() {
  uint8_t payload[4 + 4 + 2 + 1 + 200];
  put32(payload, id_);
  put32(payload + 4, size_);
  put16(payload + 8, kBlockSize);
  const size_t length = name_.size();
  payload[10] = static_cast<uint8_t>(length);
  memcpy(payload + 11, name_.data(), length);
  send(offer_, 0, payload, 11 + length);
  state_ = State::kOffered;
  sentAt_ = io_->now();
}

void Sender::sendBlock(bool resend) {
  if (resend) {
    ++retries_;
    ++retriesTotal_;
    if (retries_ > kMaxRetries) {
      fail("o receptor parou de responder");
      return;
    }
  } else {
    const uint32_t remaining = size_ - confirmed_;
    const size_t want = remaining < kBlockSize ? remaining : kBlockSize;
    blockLength_ = io_->readFile(confirmed_, data_, want);
    if (blockLength_ != want) {
      fail("erro ao ler o arquivo no MicroSD");
      return;
    }
    blockCrc_ = crc32(data_, blockLength_, crc_);
    retries_ = 0;
  }
  send(Type::kData, block_, data_, blockLength_);
  sentAt_ = io_->now();
}

void Sender::sendEnd(bool resend) {
  if (resend) {
    ++retriesTotal_;
    if (++retries_ > kMaxRetries) {
      fail("o receptor não confirmou o fim");
      return;
    }
  } else {
    retries_ = 0;
  }
  uint8_t payload[12];
  put32(payload, id_);
  put32(payload + 4, size_);
  put32(payload + 8, crc_);
  send(Type::kEnd, 0, payload, sizeof(payload));
  state_ = State::kEnding;
  sentAt_ = io_->now();
}

void Sender::handle(Type type, uint32_t seq, const uint8_t* payload, size_t length) {
  const bool forUs = length >= 4 && get32(payload) == id_;
  switch (type) {
    case Type::kHello: {
      receiverSeen_ = true;
      lastHelloAt_ = io_->now();
      assistantSeen_ = length >= 9 && memcmp(payload, "TEMBED-PC", 9) == 0;
      assistantTasks_ = assistantSeen_ && length >= 11 && payload[10] >= 1;
      uint8_t ack[3 + 48];
      ack[0] = kVersion;
      put16(ack + 1, kBlockSize);
      const size_t n = deviceName_.size() < 48 ? deviceName_.size() : 48;
      memcpy(ack + 3, deviceName_.data(), n);
      send(Type::kHelloAck, 0, ack, 3 + n);
      // The receiver says hello only while idle: an offer it has not answered
      // was lost (or it restarted), so it is sent again.
      if (state_ == State::kWaitingReceiver || state_ == State::kOffered) sendOffer();
      break;
    }
    case Type::kAccept:
      if (state_ != State::kOffered || !forUs) break;
      savedName_.assign(reinterpret_cast<const char*>(payload + 4), length - 4);
      state_ = State::kSending;
      block_ = 0;
      confirmed_ = 0;
      crc_ = 0;
      retries_ = 0;
      if (size_ == 0) {
        sendEnd(false);
      } else {
        sendBlock(false);
      }
      break;
    case Type::kReject: {
      if (state_ != State::kOffered || !forUs) break;
      char why[64];
      snprintf(why, sizeof(why), "recusado: %.*s", static_cast<int>(length - 4 > 40 ? 40 : length - 4),
               reinterpret_cast<const char*>(payload + 4));
      snprintf(error_, sizeof(error_), "%s", why);
      state_ = State::kFailed;
      break;
    }
    case Type::kAck:
      if (state_ != State::kSending || !forUs || seq != block_) break;
      confirmed_ += static_cast<uint32_t>(blockLength_);
      crc_ = blockCrc_;
      ++block_;
      if (confirmed_ >= size_) {
        sendEnd(false);
      } else {
        sendBlock(false);
      }
      break;
    case Type::kNak:
      if (state_ == State::kSending && forUs && seq == block_) sendBlock(true);
      break;
    case Type::kDone: {
      if (state_ != State::kEnding || !forUs || length < 5) break;
      const DoneStatus status = static_cast<DoneStatus>(payload[4]);
      if (length > 5) savedName_.assign(reinterpret_cast<const char*>(payload + 5), length - 5);
      if (status == DoneStatus::kOk) {
        state_ = State::kDone;
      } else {
        snprintf(error_, sizeof(error_), "%s",
                 status == DoneStatus::kCrcMismatch    ? "o arquivo chegou diferente (CRC)"
                 : status == DoneStatus::kSizeMismatch ? "o arquivo chegou com outro tamanho"
                                                       : "o computador não conseguiu gravar");
        state_ = State::kFailed;
      }
      break;
    }
    case Type::kCancel:
      if (!active() || !forUs) break;
      if (length > 4) {
        snprintf(error_, sizeof(error_), "cancelado no computador: %.*s",
                 static_cast<int>(length - 4 > 36 ? 36 : length - 4), reinterpret_cast<const char*>(payload + 4));
      } else {
        snprintf(error_, sizeof(error_), "cancelado no computador");
      }
      state_ = State::kCancelled;
      break;
    default:
      if (extension_ != nullptr) extension_->onFrame(type, seq, payload, length);
      break;
  }
}

void Sender::poll(uint32_t budgetMs) {
  if (io_ == nullptr) return;
  const uint32_t start = io_->now();
  uint8_t buffer[256];
  do {
    const size_t n = io_->read(buffer, sizeof(buffer));
    if (n == 0) break;
    for (size_t i = 0; i < n; ++i) {
      if (!decoder_.feed(buffer[i])) continue;
      do {
        handle(decoder_.type(), decoder_.seq(), decoder_.payload(), decoder_.length());
      } while (decoder_.next());
    }
  } while (io_->now() - start < budgetMs);

  const uint32_t now = io_->now();
  if (now - sentAt_ < timeoutMs_) return;
  switch (state_) {
    case State::kOffered:
      ++retriesTotal_;
      if (++retries_ > kMaxRetries) {
        fail("o receptor não respondeu");
      } else {
        sendOffer();
      }
      break;
    case State::kSending:
      sendBlock(true);
      break;
    case State::kEnding:
      sendEnd(true);
      break;
    default:
      break;
  }
}

}  // namespace xfer
