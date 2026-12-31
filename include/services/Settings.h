#pragma once

#include <Arduino.h>

// Small persistent preferences (NVS namespace "tembed-cfg").  Secrets such as
// API keys and Wi-Fi passwords live in their own services, never here.
struct SettingsData {
  uint8_t brightness{16};          // 1..16 (AW9364 steps)
  bool invertColors{false};        // panel inversion toggle (TFT_INVERSION_ON is the default)
  bool swapRedBlue{false};         // for panels wired RGB instead of BGR
  bool fastDisplay{true};          // panel clock: 80 MHz, or 40 MHz
  bool invertEncoder{false};
  uint8_t encoderStep{2};          // quadrature transitions per detent: 1, 2 or 4
  uint8_t timezone{0};             // index into Settings::kTimezones
  uint8_t ledBrightness{20};       // WS2812, 0..255
  uint16_t screenTimeoutS{60};     // dim after inactivity; 0 = never
  uint16_t screenOffS{300};        // turn the screen off after inactivity; 0 = never
  bool powerSave{true};            // CPU at 80 MHz while the screen is off
  bool gridKeyboard{false};        // write text on the grid instead of the smart keyboard
  char userName[25]{};             // for the greeting; empty = none
};

class Settings {
 public:
  struct Timezone {
    const char* label;
    const char* posix;
  };
  static const Timezone kTimezones[];
  static const uint8_t kTimezoneCount;

  void begin();
  SettingsData& data();
  bool save();
  const char* timezonePosix() const;
  const char* timezoneLabel() const;

 private:
  SettingsData data_{};
};
