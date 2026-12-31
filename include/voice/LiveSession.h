#pragma once

#include <atomic>
#include <functional>
#include <mutex>

#include "core/Psram.h"
#include "voice/Codec.h"
#include "voice/PcmRing.h"

namespace voice {

constexpr uint32_t kMicRate = 16000;     // what the Live API listens to
constexpr uint32_t kSpeechRate = 24000;  // what Gemini speaks

// Base64 PCM from the network -> the speaker's queue.  When the queue is full
// (Gemini sends faster than it is played) it waits for room.
class SpeechSink {
 public:
  // Sleeps a moment; false gives up on this piece.
  using Wait = std::function<bool()>;
  explicit SpeechSink(PcmRing& ring) : ring_(ring) {}
  void begin() { decoder_.reset(), position_ = 0, skip_ = 0, total_ = 0; }
  void feed(const char* base64, size_t length, bool last, const Wait& wait);
  size_t total() const { return total_; }  // bytes of sound queued

 private:
  PcmRing& ring_;
  Base64Decoder decoder_;
  size_t position_{0};
  size_t skip_{0};  // WAV header, when there is one
  size_t total_{0};
};

struct LiveConfig {
  const char* model{""};
  const char* voice{""};
  PString system;
  PString tools;  // JSON array of the functions, or empty
};

// A function that Gemini asked for.  It says nothing else until answered.
struct LiveCall {
  PString id;
  PString name;
  PString input;  // JSON object
};

struct LiveResult {
  PString id;
  PString name;
  PString text;
  bool failed{false};
};

// The network under a conversation.
class LiveTransport {
 public:
  virtual ~LiveTransport() = default;
  // Waits up to `waitMs`; bytes read, 0 when nothing came, -1 when closed.
  virtual int read(uint8_t* buffer, size_t size, uint32_t waitMs) = 0;
  virtual bool write(const uint8_t* data, size_t length) = 0;
  virtual uint32_t now() = 0;
  virtual void sleep(uint32_t ms) = 0;
  virtual uint32_t random() = 0;
};

// A spoken conversation with the Gemini Live API over one WebSocket: the
// microphone goes up, Gemini notices when the person stops talking and the
// answer comes back as speech, with the transcript of both sides.
//
// run() is the network side (AI task); everything under "interface side" is
// called from the UI task.  Holds atomics: keep it in internal RAM.
class LiveSession : private JsonStream::Handler, private ws::Reader::Handler {
 public:
  enum class End : uint8_t { kCancelled, kClosed, kLost, kReconnect };

  explicit LiveSession(PcmRing& speech) : speech_(speech), sink_(speech), json_(*this), frames_(*this) {}

  // Before a conversation, with both sides quiet.  `micMemory`: a power of
  // two.  `resume` keeps what is needed to continue the last one.
  void begin(uint8_t* micMemory, size_t micCapacity, bool resume);

  // Interface side.
  bool ready() const { return ready_.load(); }        // listening to the microphone
  bool answering() const { return turnOpen_.load(); }  // more speech is coming
  uint32_t turns() const { return turns_.load(); }     // answers finished or interrupted
  uint32_t interruptions() const { return interruptions_.load(); }
  size_t pushMic(const int16_t* samples, size_t count) { return mic_.write(samples, count * 2) / 2; }
  void endUtterance() { flushMic_ = true; }  // the person is done talking
  void skipAnswer();                         // silence the current answer
  // Functions to carry out; false when there are none.  Forgets the ones of a
  // connection that ended.  `ticket` goes back with the answer.
  bool takeCalls(PVector<LiveCall>& calls, uint32_t& ticket);
  bool callsWaiting() const { return callsWaiting_.load(); }
  // Gemini gave up on them, or the connection they came from is gone.
  bool callsVoid(uint32_t ticket) const { return ticket != ticket_.load(); }
  // Sends the results; `before` are whole messages to send first (pictures).
  void answerCalls(uint32_t ticket, const PVector<LiveResult>& results, PVector<PString>&& before);
  // Transcripts since the last call.
  bool take(PString& heard, PString& said);

  // Network side.  One connection, already upgraded to WebSocket.
  End run(LiveTransport& link, const LiveConfig& config, const std::atomic<bool>& cancel);
  bool canResume() const { return !handle_.empty(); }
  void forget() { handle_.clear(); }
  bool everReady() const { return everReady_; }  // this connection got past the setup
  // The model of the setup does not exist for this key.
  bool modelMissing() const;
  // Why the server closed, in Portuguese.
  void describe(PString& out) const;
  // The server ended the connection, and not because of the key.
  bool refused() const;
  static void buildSetup(PString& out, const LiveConfig& config, const PString& handle);
  static void buildToolResponse(PString& out, const PVector<LiveResult>& results);

 private:
  static constexpr size_t kMicChunk = 3200;  // 100 ms
  static constexpr size_t kMaxInput = 96 * 1024;
  static constexpr size_t kMaxCalls = 8;

  void onString(const char* path, const char* text, size_t length, bool last) override;
  void onLiteral(const char* path, const char* text) override;
  void onObject(const char* path) override;
  void onData(const char* data, size_t length) override { json_.feed(data, length); }
  void onMessageEnd() override;
  void onControl(uint8_t opcode, const uint8_t* payload, size_t length) override;

  bool send(uint8_t opcode, PString& payload);
  bool sendMic();
  bool sendAnswers();
  void voidCalls();
  void goodbye();
  bool skipping() const { return skipId_.load() == turnId_.load(); }
  void closeTurn();

  PcmRing& speech_;
  SpeechSink sink_;
  JsonStream json_;
  ws::Reader frames_;
  PcmRing mic_;
  std::mutex lock_;
  PString heard_;
  PString said_;
  PVector<LiveCall> calls_;     // under lock_, like the two above
  PVector<PString> outbox_;
  std::atomic<bool> callsWaiting_{false};
  std::atomic<bool> outboxFull_{false};
  std::atomic<bool> owing_{false};  // Gemini waits for results
  std::atomic<uint32_t> ticket_{0};
  std::atomic<bool> ready_{false};
  std::atomic<bool> turnOpen_{false};
  std::atomic<bool> flushMic_{false};
  std::atomic<uint32_t> turns_{0};
  std::atomic<uint32_t> interruptions_{0};
  std::atomic<uint32_t> turnId_{1};
  std::atomic<uint32_t> skipId_{0};

  // Network side only.
  LiveTransport* link_{nullptr};
  const std::atomic<bool>* cancel_{nullptr};
  PString handle_;
  PString nextHandle_;
  PString message_;
  PVector<LiveCall> incoming_;  // of the message being read
  bool everReady_{false};
  bool goAway_{false};
  bool closed_{false};
  bool failed_{false};
  uint16_t closeCode_{0};
  PString closeReason_;
};

}  // namespace voice
