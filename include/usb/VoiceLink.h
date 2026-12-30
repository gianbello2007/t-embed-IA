#pragma once

#include <stddef.h>
#include <stdint.h>

#include "usb/TransferProtocol.h"

// Voice commands for the computer, on top of the transfer protocol.
//
// The board records the speech and sends it as a kVoiceOffer transfer; the PC
// assistant (pc/tembed_pc) transcribes it, decides what to do and does it.
// From then on the assistant reports where it is with kVoiceState:
//
//   id u32 | stage u8 | step u8 | total u8 | heard length u16 | heard | detail
//
// `seq` grows with every state.  The board confirms each one (kVoiceAck) and
// the assistant repeats the latest until it is confirmed.  The board answers a
// question, or cancels, with kVoiceReply, repeated until the state changes.
// Pure logic, tested on the host against the Python assistant.
namespace voice {

enum class Stage : uint8_t {
  kNone = 0,
  kTranscribing = 1,  // audio arrived, recognising the speech
  kThinking = 2,      // heard; working out what to do
  kConfirm = 3,       // detail = what it will do; waits for the board
  kRunning = 4,       // detail = action, step/total
  kDone = 5,          // detail = what was done
  kFailed = 6,        // detail = why
  kCancelled = 7,
};

inline bool finished(Stage stage) {
  return stage == Stage::kDone || stage == Stage::kFailed || stage == Stage::kCancelled;
}

struct Status {
  uint32_t id{0};
  Stage stage{Stage::kNone};
  uint8_t step{0};
  uint8_t total{0};
  char heard[241]{};
  char detail[241]{};
};

class Link : public xfer::Sender::Extension {
 public:
  static constexpr uint32_t kReplyEveryMs = 500;
  // The assistant repeats its state while it works; silence this long means
  // it was closed or the cable was pulled.
  static constexpr uint32_t kSilenceMs = 12000;

  void begin(xfer::Sender& sender, xfer::Sender::Io& io);
  void open(uint32_t id);  // a new command: forgets the previous one
  void close();
  void reply(bool accept);
  void onFrame(xfer::Type type, uint32_t seq, const uint8_t* payload, size_t length) override;
  // After Sender::poll(): repeats the reply and watches for silence.
  void tick();

  const Status& status() const { return status_; }
  uint32_t version() const { return version_; }  // changes with status()

 private:
  void sendReply();

  xfer::Sender* sender_{nullptr};
  xfer::Sender::Io* io_{nullptr};
  Status status_;
  uint32_t version_{0};
  uint32_t lastSeq_{0};
  uint32_t heardAt_{0};
  uint32_t repliedAt_{0};
  bool open_{false};
  bool replying_{false};
  bool accept_{false};
};

}  // namespace voice
