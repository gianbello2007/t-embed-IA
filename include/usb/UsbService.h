#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "core/Psram.h"
#include "usb/KeyLayout.h"
#include "usb/TransferProtocol.h"
#include "usb/VoiceLink.h"

class SpiBus;
class USBCDC;
class USBHIDKeyboard;

// USB device mode: a HID keyboard and a CDC data port for the receiver
// program, on the ESP32-S3's USB-OTG controller.
//
// The board boots in console mode (USB Serial/JTAG: serial console and Web
// Flasher).  Both controllers share the single USB PHY, so activate() moves
// the PHY to USB-OTG until the next restart: the console and the Web Flasher
// stop answering, and restartToConsole() brings them back.  Typing runs in
// its own task, one stroke at a time, only while a job started by the user is
// active; the transfer task answers the receiver and sends files on request.
class UsbService {
 public:
  enum class Newline : uint8_t { kEnter = 0, kShiftEnter = 1, kSpace = 2 };
  struct Prefs {
    hid::Layout layout{hid::Layout::kAbnt2};
    uint8_t speed{2};  // index into kSpeeds
    bool tabsAsSpaces{false};
    bool stripIndent{false};
    Newline newline{Newline::kEnter};
  };
  static constexpr uint8_t kSpeedCount = 5;
  static const uint16_t kSpeeds[kSpeedCount];  // keystrokes per second
  static const char* speedLabel(uint8_t index);
  static const char* newlineLabel(Newline mode);

  enum class TypeState : uint8_t { kIdle, kTyping, kPaused, kWaitingHost, kDone, kCancelled };
  struct TypeStatus {
    TypeState state{TypeState::kIdle};
    size_t done{0};
    size_t total{0};
  };

  struct SendStatus {
    xfer::Sender::State state{xfer::Sender::State::kIdle};
    uint32_t confirmed{0};
    uint32_t size{0};
    uint32_t retries{0};
    uint32_t startedAt{0};
    char name[64]{};
    char saved[64]{};
    char error[64]{};
  };

  void begin(SpiBus& bus);
  Prefs& prefs() { return prefs_; }
  void savePrefs();

  bool active() const { return active_; }
  // Switches to USB mode.  Returns false (with a reason) when it cannot.
  bool activate(const char*& error);
  bool mounted() const;    // the computer configured the device
  bool suspended() const { return suspended_; }
  bool capsLock() const { return (leds_ & 0x02) != 0; }
  // Gives the PHY back to the USB Serial/JTAG controller and restarts.
  [[noreturn]] void restartToConsole();

  // Converts text with the current layout and options.  Trailing line breaks
  // are dropped (a final Enter would run a terminal command by itself).
  hid::Conversion prepare(const char* text, size_t length, PVector<hid::Stroke>& out) const;
  // Starts typing `strokes` (taken over).  False when not active or busy.
  bool startTyping(PVector<hid::Stroke>& strokes);
  void setPaused(bool paused) { paused_ = paused; }
  void cancelTyping() { cancel_ = true; }
  TypeStatus typeStatus() const;
  bool typing() const;
  // One key or shortcut pressed by the user (not while a text is typing).
  bool tapKey(uint8_t modifiers, uint8_t key);

  bool receiverConnected() const;  // the receiver said hello recently
  bool startSend(const char* path, const char*& error);
  void cancelSend() { cancelSend_ = true; }
  SendStatus sendStatus() const;
  bool sending() const;

  // Voice commands: the PC assistant (pc/tembed_pc) is listening on the port.
  bool assistantConnected() const { return receiverConnected() && assistantSeen_; }
  // Sends a recording to the assistant and takes ownership of `wav` (freed
  // with heap_caps_free when no longer needed, also when this returns false).
  bool startVoice(uint8_t* wav, size_t bytes, const char*& error);
  // Sends a request of the AI ({"tool": …, "input": …}); it then goes like a
  // voice command: voiceStatus(), replyVoice(), cancelVoice().
  bool startTask(const PString& json, const char*& error);
  bool assistantTasks() const { return assistantConnected() && assistantTasks_; }
  // A voice command or a request that has not ended.
  bool commandActive() const;
  // Text or picture that came with the current state; hands it over.
  bool takeData(voice::DataKind& kind, PString& out);
  void replyVoice(bool accept) { voiceReply_ = accept ? 1 : 2; }
  // Drops the command: stops the audio, or tells the assistant to stop.
  void cancelVoice();
  voice::Status voiceStatus() const;

  // Called from the USB event task.
  void markSuspended(bool suspended) { suspended_ = suspended; }
  void markLeds(uint8_t leds) { leds_ = leds; }

 private:
  static void typerTask(void* arg);
  static void transferTask(void* arg);
  void typerLoop();
  void transferLoop();
  bool pressRelease(uint8_t modifiers, uint8_t key, uint32_t holdMs);
  void publish();
  void publishVoice();
  bool startCommand(uint8_t* data, size_t bytes, xfer::Type offer, const char*& error);

  SpiBus* bus_{nullptr};
  Prefs prefs_{};
  bool active_{false};
  volatile bool suspended_{false};
  volatile uint8_t leds_{0};

  USBHIDKeyboard* keyboard_{nullptr};
  USBCDC* cdc_{nullptr};
  TaskHandle_t typer_{nullptr};
  TaskHandle_t transfer_{nullptr};

  // Typing job (owned by the typer task while running).
  PVector<hid::Stroke> job_;
  volatile TypeState typeState_{TypeState::kIdle};
  volatile size_t typed_{0};
  volatile size_t total_{0};
  volatile bool paused_{false};
  volatile bool cancel_{false};
  volatile bool keyBusy_{false};

  // Transfer: requests from the UI, status published by the task.
  struct Io;
  Io* io_{nullptr};
  xfer::Sender* sender_{nullptr};
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  char request_[256]{};
  volatile bool requestPending_{false};
  volatile bool cancelSend_{false};
  volatile uint32_t lastHelloAt_{0};
  volatile bool helloSeen_{false};
  SendStatus status_{};

  voice::Link* voice_{nullptr};
  uint8_t* voiceWav_{nullptr};  // handed over by startVoice()
  size_t voiceBytes_{0};
  xfer::Type voiceOffer_{xfer::Type::kVoiceOffer};
  volatile uint8_t voiceReply_{0};  // 1 = do it, 2 = cancel
  volatile bool assistantSeen_{false};
  volatile bool assistantTasks_{false};
  uint32_t voiceVersion_{0};
  voice::Status voiceStatus_{};
  PString voiceData_;
  voice::DataKind voiceDataKind_{voice::DataKind::kText};
};
