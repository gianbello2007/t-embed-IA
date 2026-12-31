#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// What the board and the phone app say to each other (docs/PHONE_APP.md).
//
// A connection (a Pipe: Bluetooth or the local network) carries frames in
// order:
//
//   type u8 | id u8 | length u16 | payload          (little endian)
//
// The phone numbers its requests 1..255; answers carry the number of the
// request, and what the board sends on its own carries 0.  The mirror of
// this file in the app is Protocol.kt.
namespace phone {

constexpr uint8_t kVersion = 1;
constexpr size_t kHeader = 4;
constexpr size_t kMaxPayload = 4096;
constexpr size_t kMaxPath = 255;

enum class Type : uint8_t {
  // Phone -> board.
  kHello = 0x01,      // version u8, phone name str8
  kPing = 0x02,       // anything, echoed
  kStatus = 0x03,     // asks for a status now
  kInput = 0x04,      // InputEventType u8, times u8 (no answer)
  kText = 0x05,       // flags u8 (kTextDone), text
  kClock = 0x06,      // unix time u32
  kWifi = 0x07,       // asks for a connection on the local network
  kScreen = 0x08,     // shortest time between frames, ms u8 (0: stop)
  kScreenAck = 0x09,  // sequence u8 of a frame drawn (no answer)
  kList = 0x10,       // path
  kMakeFolder = 0x12, // path
  kRename = 0x13,     // from str16, to str16
  kDelete = 0x14,     // path (a folder goes with what is inside)
  kSpace = 0x18,
  kGet = 0x20,        // offset u32, path
  kPut = 0x21,        // token u32, size u32, PutMode u8, path
  kPutData = 0x22,    // bytes (no answer but kPutAck now and then)
  kPutEnd = 0x23,     // crc32 u32 of the whole file
  kCancel = 0x24,     // the transfer in progress (no answer)

  // Board -> phone.
  kInfo = 0x81,       // version u8, width u16, height u16, firmware str8, name str8
  kPong = 0x82,
  kStatusIs = 0x83,   // see Status::write
  kWifiIs = 0x87,     // ip u8[4], port u16, key u8[32]
  kFrame = 0x88,      // sequence u8, flags u8 (kFrameKey, kFrameLast), coded pixels
  kEntries = 0x90,    // last u8, then: folder u8, size u32, modified u32, name str8
  kSpaceIs = 0x98,    // total u64, free u64
  kGetStart = 0xA0,   // size u32, modified u32
  kGetData = 0xA1,    // bytes
  kGetEnd = 0xA2,     // crc32 u32 of the bytes sent (from the offset on)
  kPutReady = 0xA3,   // offset u32 to continue from, window u32
  kPutAck = 0xA4,     // received u32
  kPutDone = 0xA5,    // path saved
  kOk = 0xFE,
  kError = 0xFF,      // Error u8, reason in Portuguese
};

constexpr uint8_t kTextDone = 1;  // and press the keyboard's OK
constexpr uint8_t kFrameKey = 1;   // coded against a black screen
constexpr uint8_t kFrameLast = 2;  // the frame is complete

enum class PutMode : uint8_t { kNew = 0, kReplace = 1, kKeepBoth = 2 };

enum class Error : uint8_t {
  kBadRequest = 1,
  kNotFound = 2,
  kExists = 3,
  kNoCard = 4,
  kDenied = 5,
  kStorage = 6,
  kNoKeyboard = 7,
  kNoWifi = 8,
  kDamaged = 9,
  kBusy = 10,
};

// Cursor over a payload; reading past the end gives zeros and clears ok().
class Reader {
 public:
  Reader(const uint8_t* data, size_t size) : p_(data), left_(size) {}
  bool ok() const { return ok_; }
  size_t left() const { return left_; }
  const uint8_t* here() const { return p_; }
  uint8_t u8() { return static_cast<uint8_t>(number(1)); }
  uint16_t u16() { return static_cast<uint16_t>(number(2)); }
  uint32_t u32() { return number(4); }
  // Copies a string of `length` bytes; false when it does not fit or has a NUL.
  bool text(size_t length, char* out, size_t capacity) {
    if (!ok_ || length > left_ || length >= capacity || memchr(p_, 0, length) != nullptr) {
      ok_ = false;
      out[0] = '\0';
      return false;
    }
    memcpy(out, p_, length);
    out[length] = '\0';
    p_ += length;
    left_ -= length;
    return true;
  }

 private:
  uint32_t number(size_t bytes) {
    if (left_ < bytes) {
      ok_ = false;
      left_ = 0;
      return 0;
    }
    uint32_t value = 0;
    for (size_t i = 0; i < bytes; ++i) value |= static_cast<uint32_t>(p_[i]) << (8 * i);
    p_ += bytes;
    left_ -= bytes;
    return value;
  }

  const uint8_t* p_;
  size_t left_;
  bool ok_{true};
};

// Builds a frame in `buffer` (kHeader + kMaxPayload bytes).  What does not
// fit is left out and clears ok().
class Writer {
 public:
  Writer(uint8_t* buffer, Type type, uint8_t id) : buffer_(buffer) {
    buffer_[0] = static_cast<uint8_t>(type);
    buffer_[1] = id;
  }
  bool ok() const { return ok_; }
  size_t length() const { return used_; }  // of the payload
  size_t room() const { return kMaxPayload - used_; }
  Writer& u8(uint8_t v) { return number(v, 1); }
  Writer& u16(uint16_t v) { return number(v, 2); }
  Writer& u32(uint32_t v) { return number(v, 4); }
  Writer& u64(uint64_t v) { return number(v, 8); }
  Writer& bytes(const void* data, size_t size) {
    if (size > room()) {
      ok_ = false;
      return *this;
    }
    memcpy(buffer_ + kHeader + used_, data, size);
    used_ += size;
    return *this;
  }
  Writer& text(const char* s) { return bytes(s, strlen(s)); }
  Writer& str8(const char* s) {
    const size_t n = strlen(s) < 255 ? strlen(s) : 255;
    return u8(static_cast<uint8_t>(n)).bytes(s, n);
  }
  // Closes the header; the frame is `buffer`, this many bytes.
  size_t finish() {
    buffer_[2] = static_cast<uint8_t>(used_);
    buffer_[3] = static_cast<uint8_t>(used_ >> 8);
    return kHeader + used_;
  }

 private:
  Writer& number(uint64_t v, size_t size) {
    uint8_t raw[8];
    for (size_t i = 0; i < size; ++i) raw[i] = static_cast<uint8_t>(v >> (8 * i));
    return bytes(raw, size);
  }

  uint8_t* buffer_;
  size_t used_{0};
  bool ok_{true};
};

// The board, as the app shows it.
struct Status {
  static constexpr uint8_t kCard = 1;
  static constexpr uint8_t kCharging = 2;
  static constexpr uint8_t kWifiOn = 4;
  static constexpr uint8_t kKeyboard = 8;  // a text field is open on the board
  static constexpr uint8_t kThinking = 16;  // the AI is answering

  uint8_t flags{0};
  uint8_t battery{255};  // percent; 255: unknown
  int8_t rssi{0};
  uint16_t millivolts{0};
  int16_t milliamps{0};
  int16_t decidegrees{0};
  uint16_t minutesLeft{0xFFFF};  // to empty, or to full while charging
  uint32_t uptime{0};            // seconds
  uint32_t freeMemory{0};        // internal, bytes
  char screen[48]{};             // title of the open screen
  char network[33]{};
  char ip[16]{};

  void write(Writer& w) const {
    w.u8(flags).u8(battery).u8(static_cast<uint8_t>(rssi)).u16(millivolts);
    w.u16(static_cast<uint16_t>(milliamps)).u16(static_cast<uint16_t>(decidegrees)).u16(minutesLeft);
    w.u32(uptime).u32(freeMemory).str8(screen).str8(network).str8(ip);
  }
  // Something worth telling at once changed (not the counters).
  bool differs(const Status& other) const {
    return flags != other.flags || battery != other.battery || strcmp(screen, other.screen) != 0 ||
           strcmp(network, other.network) != 0 || strcmp(ip, other.ip) != 0;
  }
};

}  // namespace phone
