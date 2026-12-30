#pragma once

#include "core/App.h"
#include "ui/Mascot.h"
#include "core/Psram.h"
#include "ui/Sheet.h"
#include "usb/UsbService.h"

// Types a text on the computer through the USB keyboard, with the user in
// control at every step:
//
//   preview    what will be typed, the layout, line breaks that become Enter,
//              characters the layout cannot type; nothing is sent yet
//   countdown  3 s to click the target window ("Digitar agora" starts it)
//   typing     progress; press pauses/continues, rotate changes the speed,
//              button cancels at once
//
// Typing only happens while this screen is open: leaving it cancels the job.
// A final line break is never typed, so a command is never run by itself.
class HidTypeApp : public App {
 public:
  void begin(UsbService& usb) { usb_ = &usb; }
  // Configure before pushing.  `source` names the origin (file, block…).
  void open(const char* text, size_t length, const char* source);

  const char* name() const override { return "Digitar no PC"; }
  Icon icon() const override { return Icon::kKeyboard; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;
  bool keepAwake() const override { return phase_ == Phase::kCountdown || phase_ == Phase::kTyping; }

 private:
  enum class Phase : uint8_t { kPreview, kCountdown, kTyping, kFinished };
  enum Action : int { kTypeNow = 1, kActivate, kLayout, kSpeed, kNewline, kTabs, kIndent, kClose };

  void prepare();
  void openActions();
  void runAction(int action);
  void startCountdown();
  void drawPreview(Gfx& gfx);
  void drawCountdown(Gfx& gfx);
  void drawTyping(Gfx& gfx);
  void drawFinished(Gfx& gfx);
  uint32_t estimatedSeconds(size_t strokes) const;

  UsbService* usb_{nullptr};
  PString text_;
  char source_[48]{};
  PVector<hid::Stroke> strokes_;
  hid::Conversion conversion_{};
  size_t breaks_{0};  // line breaks in the text (after the final ones are dropped)
  Phase phase_{Phase::kPreview};
  uint32_t countdownStart_{0};
  UsbService::TypeStatus status_{};
  bool prefsChanged_{false};
  Sheet sheet_;
  Mascot mascot_;
};
