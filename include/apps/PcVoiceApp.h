#pragma once

#include "core/App.h"
#include "ui/Mascot.h"
#include "usb/UsbService.h"

class Microphone;

// "Voz no PC": speak a command and the computer carries it out.
//
// The recording goes over the USB cable to the T-Embed PC program
// (pc/tembed_pc), which recognises the speech, works out the actions and runs
// them; this screen follows its progress and answers its questions.  Nothing
// here needs Wi-Fi.
//   press: speak / send / choose · user button: cancel, then leave
class PcVoiceApp : public App {
 public:
  void begin(Microphone& mic, UsbService& usb);

  const char* name() const override { return "Voz no PC"; }
  const char* summary() const override { return "Fale e o computador faz"; }
  Icon icon() const override { return Icon::kComputer; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;
  bool keepAwake() const override { return stage_ == Stage::kRecording || stage_ == Stage::kWorking; }

 private:
  enum class Stage : uint8_t {
    kIdle,       // waiting for a command (or for the computer)
    kRecording,
    kWorking,    // sending, recognising, asking, running
    kResult,     // done, failed or cancelled
  };
  // What stands between the board and the assistant.
  enum class LinkState : uint8_t { kUsbOff, kNoCable, kNoAssistant, kWrongProgram, kReady };

  LinkState link() const;
  void record();
  void send();
  void finish(bool good, const char* message);
  void drawIdle(Gfx& gfx);
  void drawRecording(Gfx& gfx);
  void drawWorking(Gfx& gfx);
  void drawConfirm(Gfx& gfx);
  void drawResult(Gfx& gfx);

  Microphone* mic_{nullptr};
  UsbService* usb_{nullptr};
  Mascot mascot_;
  Stage stage_{Stage::kIdle};
  LinkState shownLink_{LinkState::kUsbOff};
  UsbService::SendStatus sent_{};
  voice::Status voice_{};
  bool confirmYes_{false};
  bool answered_{false};
  bool good_{false};
  char message_[241]{};
  uint32_t enteredAt_{0};
  uint32_t shownExample_{0};
};
