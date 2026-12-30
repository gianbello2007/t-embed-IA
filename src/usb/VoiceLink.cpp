#include "usb/VoiceLink.h"

#include <stdio.h>
#include <string.h>

namespace voice {

namespace {
constexpr size_t kHead = 9;  // id, stage, step, total, heard length

// Copies UTF-8 without cutting a character in half.
void copyText(char* out, size_t size, const uint8_t* text, size_t length) {
  size_t n = length < size - 1 ? length : size - 1;
  if (n < length) {
    while (n > 0 && (text[n] & 0xC0) == 0x80) --n;
  }
  memcpy(out, text, n);
  out[n] = '\0';
}
}  // namespace

void Link::begin(xfer::Sender& sender, xfer::Sender::Io& io) {
  sender_ = &sender;
  io_ = &io;
  sender.setExtension(this);
}

void Link::open(uint32_t id) {
  status_ = Status();
  status_.id = id;
  ++version_;
  lastSeq_ = 0;
  heardAt_ = io_->now();
  open_ = true;
  replying_ = false;
}

void Link::close() {
  open_ = false;
  replying_ = false;
  status_ = Status();
  ++version_;
}

void Link::reply(bool accept) {
  if (!open_ || finished(status_.stage)) return;
  if (accept && status_.stage != Stage::kConfirm) return;  // nothing was asked
  accept_ = accept;
  replying_ = true;
  sendReply();
}

void Link::sendReply() {
  uint8_t payload[5];
  xfer::put32(payload, status_.id);
  payload[4] = accept_ ? 1 : 0;
  sender_->sendFrame(xfer::Type::kVoiceReply, 0, payload, sizeof(payload));
  repliedAt_ = io_->now();
}

void Link::onFrame(xfer::Type type, uint32_t seq, const uint8_t* payload, size_t length) {
  if (type != xfer::Type::kVoiceState || length < kHead) return;
  const uint32_t id = xfer::get32(payload);
  const size_t heardLength = xfer::get16(payload + 7);
  if (heardLength > length - kHead) return;
  const uint8_t stage = payload[4];
  if (stage < static_cast<uint8_t>(Stage::kTranscribing) || stage > static_cast<uint8_t>(Stage::kCancelled)) return;
  // Always confirmed, even for a command already left behind: otherwise the
  // assistant would repeat it for ever.
  sender_->sendFrame(xfer::Type::kVoiceAck, seq, payload, 4);
  if (!open_ || id != status_.id) return;
  heardAt_ = io_->now();
  if (seq <= lastSeq_ || finished(status_.stage)) return;
  lastSeq_ = seq;
  const Stage next = static_cast<Stage>(stage);
  // "Do it" answers one question only; a cancel stays until the end.
  if (finished(next) || (accept_ && next != Stage::kConfirm)) replying_ = false;
  status_.stage = next;
  status_.step = payload[5];
  status_.total = payload[6];
  copyText(status_.heard, sizeof(status_.heard), payload + kHead, heardLength);
  copyText(status_.detail, sizeof(status_.detail), payload + kHead + heardLength, length - kHead - heardLength);
  ++version_;
}

void Link::tick() {
  if (!open_ || finished(status_.stage)) return;
  const uint32_t now = io_->now();
  if (sender_->active()) {
    heardAt_ = now;  // the audio is still going out
    return;
  }
  if (now - heardAt_ > kSilenceMs) {
    status_.stage = Stage::kFailed;
    snprintf(status_.detail, sizeof(status_.detail), "O programa do computador parou de responder.");
    replying_ = false;
    ++version_;
    return;
  }
  if (replying_ && now - repliedAt_ >= kReplyEveryMs) sendReply();
}

}  // namespace voice
