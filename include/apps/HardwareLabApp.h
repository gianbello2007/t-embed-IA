#pragma once

#include "core/App.h"
#include "hardware/Battery.h"
#include "lab/AudioTools.h"
#include "lab/IrCodec.h"
#include "lab/Pn532Protocol.h"
#include "lab/RadioMath.h"
#include "ui/ListView.h"
#include "ui/Sheet.h"

// Hardware Lab: a test bench for every part of the board.
//
// Each section is its own screen.  Tests that switch something on (the
// microphone, the speaker, the NFC field, the CC1101 receiver, the IR
// receiver) do it only while their screen is open and switch it off when it
// closes.  Nothing transmits on a radio: the CC1101 only receives, the nRF24
// is only probed with CE low, and the IR LED only repeats a frame decoded from
// the user's own remote, after a confirmation.

namespace labui {
void header(Gfx& gfx, Icon icon, const char* title, const char* subtitle, uint16_t accent);
void hint(Gfx& gfx, const char* text);
// Label on the left, value on the right, in a compact row.
void row(Gfx& gfx, int16_t y, const char* label, const char* value, uint16_t valueColor = 0);
// Horizontal level bar 0..1 with a peak marker.
void meter(Gfx& gfx, int16_t x, int16_t y, int16_t w, int16_t h, float level, float peak, uint16_t color);
}  // namespace labui

// ---------------------------------------------------------------- Display

class LabDisplayScreen : public App {
 public:
  const char* name() const override { return "Display"; }
  Icon icon() const override { return Icon::kSystem; }
  bool showStatusBar() const override { return mode_ == Mode::kMenu; }
  bool ownsBacklight() const override { return mode_ == Mode::kBrightness; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  enum class Mode : uint8_t { kMenu, kColors, kGradients, kPixels, kOrientation, kBrightness, kMotion };
  void leaveMode();
  ListView list_;
  Mode mode_{Mode::kMenu};
  uint8_t variant_{0};
  uint8_t level_{16};
  uint32_t motionStart_{0};
  uint32_t fpsWindowStart_{0};
  uint32_t fpsFrames_{0};
  float fps_{0};
};

// ---------------------------------------------------------------- Input

class LabInputScreen : public App {
 public:
  const char* name() const override { return "Encoder e botões"; }
  Icon icon() const override { return Icon::kKeyboard; }
  void onEnter() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  int32_t position_{0};
  uint32_t clockwise_{0};
  uint32_t counterClockwise_{0};
  uint32_t clicks_{0};
  uint32_t longPresses_{0};
  uint32_t backClicks_{0};
  const char* last_{"—"};
  uint32_t lastAt_{0};
  float angle_{0};
};

// ---------------------------------------------------------------- LEDs

class LabLedsScreen : public App {
 public:
  const char* name() const override { return "LEDs RGB"; }
  Icon icon() const override { return Icon::kAi; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return true; }

 private:
  void apply();
  ListView list_;
  uint8_t mode_{0};
  uint32_t modeStart_{0};
  uint8_t colors_[8][3]{};
};

// ---------------------------------------------------------------- Microphone

class LabMicScreen : public App {
 public:
  const char* name() const override { return "Microfone"; }
  Icon icon() const override { return Icon::kMic; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  enum class State : uint8_t { kIdle, kRecording, kResult, kPlaying };
  void startRecording();
  void finishRecording();
  void openActions();
  void saveWav();
  State state_{State::kIdle};
  Sheet sheet_;
  float peakHold_{0};
  float history_[64]{};
  uint8_t historyIndex_{0};
  uint32_t lastSample_{0};
  // Result (captured before normalization).
  float peakDbfs_{-96};
  float rmsDbfs_{-96};
  float floorDbfs_{-96};
  uint32_t clipped_{0};
  int32_t dc_{0};
  uint32_t durationMs_{0};
  bool ownsRecording_{false};
};

// ---------------------------------------------------------------- Speaker

class LabSpeakerScreen : public App {
 public:
  const char* name() const override { return "Alto-falante"; }
  Icon icon() const override { return Icon::kPlay; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  void activate(uint16_t row);
  ListView list_;
  bool editingVolume_{false};
  int playing_{-1};
};

// ---------------------------------------------------------------- NFC

class LabNfcScreen : public App {
 public:
  const char* name() const override { return "NFC (PN532)"; }
  Icon icon() const override { return Icon::kSend; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return true; }

 private:
  pn532::TypeACard card_;
  bool hasCard_{false};
  uint32_t cardAt_{0};
  uint32_t cardsRead_{0};
};

// ---------------------------------------------------------------- CC1101

class LabCc1101Screen : public App {
 public:
  const char* name() const override { return "CC1101 (Sub-GHz)"; }
  Icon icon() const override { return Icon::kWifi; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  void probe();
  void toggleReceive();
  ListView list_;
  bool probed_{false};
  bool responded_{false};
  uint8_t partnum_{0xFF};
  uint8_t version_{0xFF};
  uint8_t marcState_{0xFF};
  size_t band_{1};
  bool receiving_{false};
  float rssi_{-120};
  float rssiPeak_{-120};
  float history_[80]{};
  uint8_t historyIndex_{0};
  uint32_t lastRead_{0};
};

// ---------------------------------------------------------------- nRF24

class LabNrf24Screen : public App {
 public:
  const char* name() const override { return "nRF24 (opcional)"; }
  Icon icon() const override { return Icon::kWifi; }
  void onEnter() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return sheet_.animating(); }

 private:
  Sheet sheet_;
  bool probed_{false};
  radio::Nrf24Probe result_;
};

// ---------------------------------------------------------------- Infrared

class LabIrScreen : public App {
 public:
  const char* name() const override { return "Infravermelho"; }
  Icon icon() const override { return Icon::kSend; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return true; }

 private:
  void openActions();
  Sheet sheet_;
  bool confirming_{false};
  bool hasFrame_{false};
  ir::Frame frame_;        // last decoded (non-repeat) frame
  uint16_t pulses_[ir::kMaxPulses]{};
  uint16_t pulseCount_{0};
  bool lastDecoded_{false};
  uint32_t lastAt_{0};
  uint32_t sent_{0};
};

// ---------------------------------------------------------------- Battery

class LabBatteryScreen : public App {
 public:
  const char* name() const override { return "Bateria"; }
  Icon icon() const override { return Icon::kBattery; }
  void onEnter() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return list_.animating(); }

 private:
  ListView list_;
  Battery::Details details_;
  uint32_t lastRead_{0};
};

// ---------------------------------------------------------------- MicroSD

class LabSdScreen : public App {
 public:
  const char* name() const override { return "MicroSD"; }
  Icon icon() const override { return Icon::kSd; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  void refresh();
  void checkFolders(bool create);
  ListView list_;
  const char* type_{""};
  uint64_t cardBytes_{0};
  uint64_t total_{0};
  uint64_t used_{0};
  uint8_t foldersOk_{0};
  uint8_t foldersTotal_{0};
};

// ---------------------------------------------------------------- menu

class HardwareLabApp : public App {
 public:
  const char* name() const override { return "Hardware Lab"; }
  const char* summary() const override { return "Teste cada peça da placa"; }
  Icon icon() const override { return Icon::kLab; }
  void onEnter() override;
  void onExit() override;
  void onResume() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return list_.animating(); }

 private:
  ListView list_;
  LabDisplayScreen display_;
  LabInputScreen input_;
  LabLedsScreen leds_;
  LabMicScreen mic_;
  LabSpeakerScreen speaker_;
  LabNfcScreen nfc_;
  LabCc1101Screen cc1101_;
  LabNrf24Screen nrf24_;
  LabIrScreen ir_;
  LabBatteryScreen battery_;
  LabSdScreen sd_;
};
