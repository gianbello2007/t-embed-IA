#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Psram.h"

// Pieces of the voice protocols, without hardware or network: base64, a
// streaming JSON reader, WebSocket frames, microphone gain and the text that
// is worth reading aloud.  Tested on the host (tests/host/test_voice_live.cpp).
namespace voice {

// Appends the base64 of `data` to `out`.
void appendBase64(PString& out, const uint8_t* data, size_t length);
// Appends `text` as a JSON string literal, with the quotes.
void appendJson(PString& out, const char* text);

// Base64 text in pieces -> bytes.
class Base64Decoder {
 public:
  void reset() { bits_ = 0, count_ = 0; }
  // Decodes up to `length` characters into `out` (room for length * 3 / 4 + 3
  // bytes); returns the bytes written.  Padding closes the last group; other
  // characters outside the alphabet are skipped.
  size_t feed(const char* text, size_t length, uint8_t* out);

 private:
  uint32_t bits_{0};
  uint8_t count_{0};
};

// Reads JSON as it arrives, without ever holding a whole message: a second of
// speech is 64 KB of base64 in one string.  Each value is reported with its
// path ("serverContent.modelTurn.parts.inlineData.data"; arrays add nothing).
// Text outside the braces is ignored, so server-sent events ("data: {...}")
// can be fed as they come.
class JsonStream {
 public:
  class Handler {
   public:
    virtual ~Handler() = default;
    // A piece of a string value, already unescaped; `last` closes the value
    // (then `length` may be 0).
    virtual void onString(const char* path, const char* text, size_t length, bool last) = 0;
    // A number, true, false or null.
    virtual void onLiteral(const char* path, const char* text) = 0;
    virtual void onObject(const char* path) = 0;
  };

  explicit JsonStream(Handler& handler) : handler_(handler) {}
  void reset();
  void feed(const char* text, size_t length);
  // From onObject(): copies that object to `out` as it was written instead of
  // walking through it.  At most `limit` bytes; a longer one comes out cut,
  // so that it is not valid JSON.
  void capture(PString& out, size_t limit) { raw_ = &out, rawLimit_ = limit; }

 private:
  enum class State : uint8_t { kStructure, kKey, kString, kLiteral };
  static constexpr uint8_t kMaxDepth = 24;
  static constexpr size_t kMaxPath = 160;

  void structure(char c);
  size_t copyRaw(const char* text, size_t length);
  size_t string(const char* text, size_t length);
  void escaped(char c);
  void emit(const char* text, size_t length);
  void codepoint(uint32_t code);
  void closeString();
  void push(bool array);
  void pop();

  Handler& handler_;
  State state_{State::kStructure};
  char path_[kMaxPath]{};
  uint16_t base_[kMaxDepth]{};  // path length outside each open container
  bool array_[kMaxDepth]{};
  uint8_t depth_{0};
  uint16_t overflow_{0};  // containers open beyond kMaxDepth
  bool expectKey_{false};
  bool backslash_{false};
  uint8_t hexLeft_{0};
  uint16_t hex_{0};
  uint16_t surrogate_{0};
  char literal_[24]{};
  uint8_t literalLength_{0};
  PString* raw_{nullptr};  // while an object is being copied
  size_t rawLimit_{0};
  uint16_t rawDepth_{0};
  bool rawString_{false};
  bool rawEscape_{false};
};

// WebSocket frames (RFC 6455).
namespace ws {
constexpr uint8_t kContinuation = 0x0;
constexpr uint8_t kText = 0x1;
constexpr uint8_t kBinary = 0x2;
constexpr uint8_t kClose = 0x8;
constexpr uint8_t kPing = 0x9;
constexpr uint8_t kPong = 0xA;
constexpr size_t kMaxHeader = 14;

// Client frame: writes the header (up to kMaxHeader bytes) to `header`,
// masks `payload` in place and returns the length of the header.
size_t encode(uint8_t opcode, uint8_t* payload, size_t length, uint32_t mask, uint8_t* header);

// Server frames, in pieces of any size.
class Reader {
 public:
  class Handler {
   public:
    virtual ~Handler() = default;
    virtual void onData(const char* data, size_t length) = 0;  // text or binary, in order
    virtual void onMessageEnd() = 0;
    virtual void onControl(uint8_t opcode, const uint8_t* payload, size_t length) = 0;
  };
  explicit Reader(Handler& handler) : handler_(handler) {}
  void reset();
  // False on a protocol error (the connection must be closed).
  bool feed(const uint8_t* data, size_t length);

 private:
  bool header();
  void finish();
  Handler& handler_;
  uint8_t header_[10]{};
  uint8_t headerLength_{0};
  bool inPayload_{false};
  bool final_{false};
  uint8_t opcode_{0};
  uint64_t left_{0};
  uint8_t control_[125]{};
  uint8_t controlLength_{0};
};
}  // namespace ws

// Steady speech level from a small microphone: follows the loudest recent
// sample and amplifies up to 16 times, without pumping up the silence.
class StreamGain {
 public:
  void reset() { envelope_ = kFloor, gain_ = 256; }
  void process(int16_t* samples, size_t count);

 private:
  static constexpr int32_t kTarget = 20000;
  static constexpr int32_t kFloor = 1250;  // kTarget / 16
  int32_t envelope_{kFloor};
  int32_t gain_{256};  // 8.8 fixed point
};

// What a voice should say of a Markdown reply: no symbols, code blocks and
// links reduced to words, at most `maxBytes` (cut at the end of a sentence).
PString speakable(const char* text, size_t length, size_t maxBytes);

}  // namespace voice
