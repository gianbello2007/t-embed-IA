#pragma once

#include <Arduino.h>

#include "core/PowerPolicy.h"

class Display;
class Rgb;
class Settings;
class SpiBus;

// Screen stages and CPU clock (Configurações → Tela).
//
//   on ──(Escurecer após)──▶ dimmed ──(Desligar após)──▶ off
//
// Off means: backlight driver shut down, ST7789 in sleep (DISPOFF + SLPIN),
// LED ring dark, no frames drawn and, with "Economia de energia", the CPU at
// 80 MHz.  Apps keep running (a reply keeps streaming, a timer keeps
// counting).  The first input after dimming or turning off only wakes the
// screen.  Apps that keep the device awake (typing over USB, a running
// script, the Lab brightness test) hold the screen on.
class PowerManager {
 public:
  void begin(Display& display, Rgb& rgb, Settings& settings, SpiBus& bus);
  // Every loop, from AppManager: time since the last input; `hold` keeps the
  // screen on.
  void update(uint32_t idleMs, bool hold);
  // Returns true when the screen was dimmed or off (the input that woke it
  // must not reach the app).
  bool wake();
  // The Settings page changed "Economia de energia" or the stages.
  void settingsChanged();

  power::Screen screen() const { return screen_; }
  bool screenOff() const { return screen_ == power::Screen::kOff; }
  uint32_t timesOff() const { return timesOff_; }

 private:
  void apply(power::Screen target);
  void panel(bool awake);
  void setCpu(uint32_t mhz);

  Display* display_{nullptr};
  Rgb* rgb_{nullptr};
  Settings* settings_{nullptr};
  SpiBus* bus_{nullptr};
  power::Screen screen_{power::Screen::kOn};
  uint32_t cpuMhz_{power::kNormalCpuMhz};
  uint32_t timesOff_{0};
};
