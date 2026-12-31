#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/Psram.h"

// T-Embed file transfer protocol over USB CDC (version 1).
//
// Frame: A5 5A | type u8 | seq u32 | length u16 | payload | crc32 u32
// (little endian; CRC-32 as in zlib, over type..payload).  A receiver program
// on the computer (tools/tembed_receiver.py) opens the serial port and says
// HELLO; the device answers HELLO_ACK and, when the user sends a file,
// OFFER → ACCEPT/REJECT → DATA/ACK (stop-and-wait, numbered blocks, resent on
// NAK or timeout) → END (size and CRC of the whole file) → DONE.  Either side
// may CANCEL.  Connecting the cable gives no access to the computer: nothing
// is written there unless the receiver is running and accepts the offer.
// Pure logic, tested on the host against the Python receiver.
namespace xfer {

constexpr uint8_t kVersion = 1;
constexpr size_t kMaxPayload = 4096;
constexpr size_t kHeaderSize = 9;  // magic(2) type(1) seq(4) length(2)
constexpr size_t kFrameOverhead = kHeaderSize + 4;
constexpr size_t kMaxFrame = kMaxPayload + kFrameOverhead;
constexpr uint16_t kBlockSize = 4096;
constexpr size_t kMaxControlPayload = 512;  // largest frame the computer sends, except:
constexpr size_t kMaxTaskPayload = 1034;    // kTaskData (voice::Link)

enum class Type : uint8_t {
  kHello = 0x01,     // receiver: "TEMBED-RX" + version
  kHelloAck = 0x02,  // device: version, max block, device name
  kOffer = 0x10,     // device: id, size, block size, name
  kAccept = 0x11,    // receiver: id, name it will save as
  kReject = 0x12,    // receiver: id, reason
  kVoiceOffer = 0x13,  // device: like kOffer, but a spoken command (WAV) for the PC assistant
  kTaskOffer = 0x14,   // device: like kOffer, but a request of the AI (JSON) for the PC assistant
  kData = 0x20,      // device: seq = block index, bytes
  kAck = 0x21,       // receiver: seq = block index, id
  kNak = 0x22,       // receiver: seq = block it expects, id
  kEnd = 0x30,       // device: id, size, crc32 of the file
  kDone = 0x31,      // receiver: id, status, saved name
  kCancel = 0x40,    // either: id, reason
  kVoiceState = 0x50,  // assistant: see usb/VoiceLink.h
  kVoiceAck = 0x51,    // device: seq = state it received, id
  kVoiceReply = 0x52,  // device: id, 1 = do it, 0 = cancel
  kTaskData = 0x53,    // assistant: seq = block index; see usb/VoiceLink.h
  kTaskAck = 0x54,     // device: seq = next block it expects, id, number
};

enum class DoneStatus : uint8_t { kOk = 0, kCrcMismatch = 1, kSizeMismatch = 2, kWriteError = 3 };

uint32_t crc32(const uint8_t* data, size_t length, uint32_t crc = 0);

// Writes one frame into `out` (at least length + kFrameOverhead bytes).
size_t encode(Type type, uint32_t seq, const uint8_t* payload, size_t length, uint8_t* out);

// Little-endian helpers for payloads.
void put16(uint8_t* p, uint16_t v);
void put32(uint8_t* p, uint32_t v);
uint16_t get16(const uint8_t* p);
uint32_t get32(const uint8_t* p);

// Byte-by-byte frame parser.  After a damaged frame it looks for the next
// magic inside the bytes already buffered, so one bad byte costs one frame.
class Decoder {
 public:
  // A damaged length costs what fits in it, so only kTaskData may go past
  // `maxPayload` (up to kMaxTaskPayload).
  explicit Decoder(size_t maxPayload = kMaxPayload) : maxPayload_(maxPayload < kMaxPayload ? maxPayload : kMaxPayload) {}
  // True when a complete, valid frame is available (until the next call).
  bool feed(uint8_t byte);
  // Another complete frame already buffered behind the current one?
  bool next();
  Type type() const { return static_cast<Type>(frame_[2]); }
  uint32_t seq() const { return get32(frame_ + 3); }
  const uint8_t* payload() const { return frame_ + kHeaderSize; }
  size_t length() const { return get16(frame_ + 7); }
  uint32_t badFrames() const { return bad_; }
  void reset() { used_ = ready_ = 0; }

 private:
  bool scan();
  void drop(size_t count);

  size_t maxPayload_;
  uint8_t frame_[kMaxFrame];
  size_t used_{0};
  size_t ready_{0};  // length of the frame at the start of the buffer, once valid
  uint32_t bad_{0};
};

// Device side of one file transfer.  The owner supplies the I/O.
class Sender {
 public:
  struct Io {
    virtual ~Io() = default;
    virtual size_t write(const uint8_t* data, size_t length) = 0;
    virtual size_t read(uint8_t* out, size_t length) = 0;  // non-blocking
    virtual uint32_t now() = 0;                             // milliseconds
    // Reads file bytes; returns how many were read (0 on error).
    virtual size_t readFile(uint32_t offset, uint8_t* out, size_t length) = 0;
  };
  // Frames that are not part of a file transfer (voice command states).
  struct Extension {
    virtual ~Extension() = default;
    virtual void onFrame(Type type, uint32_t seq, const uint8_t* payload, size_t length) = 0;
  };
  enum class State : uint8_t { kIdle, kWaitingReceiver, kOffered, kSending, kEnding, kDone, kFailed, kCancelled };

  static constexpr uint32_t kAckTimeoutMs = 1500;
  static constexpr uint8_t kMaxRetries = 6;

  void begin(Io& io, const char* deviceName);
  void setTimeout(uint32_t ms) { timeoutMs_ = ms; }  // tests use a shorter one
  // Answers HELLO even with no transfer, so the receiver can show "connected".
  void poll(uint32_t budgetMs = 20);
  bool start(const char* name, uint32_t size, uint32_t id, Type offer = Type::kOffer);
  void cancel(const char* reason = "cancelado na placa");
  void reset();
  void setExtension(Extension* extension) { extension_ = extension; }
  // Sends one frame of an extension (same task as poll()).
  void sendFrame(Type type, uint32_t seq, const uint8_t* payload, size_t length) { send(type, seq, payload, length); }

  State state() const { return state_; }
  bool active() const;
  bool receiverSeen() const { return receiverSeen_; }
  uint32_t lastHelloAt() const { return lastHelloAt_; }
  // The last hello came from the PC assistant (tembed_pc), which also runs
  // voice commands, and not from the plain file receiver.
  bool assistantSeen() const { return assistantSeen_; }
  // That assistant also knows the requests of the AI (kTaskOffer).
  bool assistantTasks() const { return assistantTasks_; }
  uint32_t bytesConfirmed() const { return confirmed_; }
  uint32_t size() const { return size_; }
  uint32_t retries() const { return retriesTotal_; }
  const char* error() const { return error_; }
  const PString& savedName() const { return savedName_; }

 private:
  void handle(Type type, uint32_t seq, const uint8_t* payload, size_t length);
  void send(Type type, uint32_t seq, const uint8_t* payload, size_t length);
  void sendOffer();
  void sendBlock(bool resend);
  void sendEnd(bool resend);
  void fail(const char* why);

  Io* io_{nullptr};
  Extension* extension_{nullptr};
  Type offer_{Type::kOffer};
  Decoder decoder_{kMaxControlPayload};
  PString deviceName_;
  State state_{State::kIdle};
  PString name_;
  uint32_t id_{0};
  uint32_t size_{0};
  uint32_t block_{0};      // block being sent
  uint32_t confirmed_{0};  // bytes acknowledged
  uint32_t crc_{0};        // CRC of confirmed blocks
  uint32_t blockCrc_{0};   // CRC including the block in flight
  size_t blockLength_{0};
  uint32_t sentAt_{0};
  uint32_t timeoutMs_{kAckTimeoutMs};
  uint8_t retries_{0};
  uint32_t retriesTotal_{0};
  bool receiverSeen_{false};
  bool assistantSeen_{false};
  bool assistantTasks_{false};
  uint32_t lastHelloAt_{0};
  PString savedName_;
  char error_[64]{};
  uint8_t frame_[kMaxFrame];
  uint8_t data_[kBlockSize];
};

}  // namespace xfer
