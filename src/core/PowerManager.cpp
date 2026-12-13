#include "core/PowerManager.h"

#include "hardware/Display.h"
#include "hardware/Rgb.h"
#include "hardware/SpiBus.h"
#include "services/Settings.h"

namespace {
constexpr uint8_t kDimLevel = 2;           // AW9364 step while dimmed
constexpr uint8_t kSt7789DisplayOff = 0x28;
constexpr uint8_t kSt7789DisplayOn = 0x29;
constexpr uint8_t kSt7789SleepIn = 0x10;
constexpr uint8_t kSt7789SleepOut = 0x11;
constexpr uint32_t kSleepOutSettleMs = 10;  // datasheet: 5 ms before the next command
}  // namespace

void PowerManager::begin(Display& display, Rgb& rgb, Settings& settings, SpiBus& bus) {
  display_ = &display;
  rgb_ = &rgb;
  settings_ = &settings;
  bus_ = &bus;
  screen_ = power::Screen::kOn;
  cpuMhz_ = getCpuFrequencyMhz();
}

void PowerManager::update(uint32_t idleMs, bool hold) {
  if (display_ == nullptr) return;
  if (hold) {
    if (screen_ != power::Screen::kOn) apply(power::Screen::kOn);
    return;
  }
  const SettingsData& cfg = settings_->data();
  const power::Screen target = power::screenFor(idleMs, cfg.screenTimeoutS, cfg.screenOffS);
  // Stages only move forward on their own; input brings the screen back.
  if (static_cast<uint8_t>(target) > static_cast<uint8_t>(screen_)) apply(target);
}

bool PowerManager::wake() {
  if (display_ == nullptr || screen_ == power::Screen::kOn) return false;
  apply(power::Screen::kOn);
  return true;
}

void PowerManager::settingsChanged() {
  if (screen_ == power::Screen::kOff) setCpu(power::cpuMhzFor(screen_, settings_->data().powerSave));
}

void PowerManager::apply(power::Screen target) {
  if (target == screen_) return;
  const SettingsData& cfg = settings_->data();
  const power::Screen previous = screen_;
  screen_ = target;
  switch (target) {
    case power::Screen::kOn:
      setCpu(power::kNormalCpuMhz);
      if (previous == power::Screen::kOff) {
        panel(true);
        rgb_->setSuspended(false);
      }
      display_->setBacklight(cfg.brightness);
      break;
    case power::Screen::kDimmed:
      display_->setBacklight(min<uint8_t>(kDimLevel, cfg.brightness));
      break;
    case power::Screen::kOff:
      ++timesOff_;
      display_->setBacklight(0);
      panel(false);
      rgb_->setSuspended(true);
      setCpu(power::cpuMhzFor(target, cfg.powerSave));
      break;
  }
}

void PowerManager::panel(bool awake) {
  // Raw ST7789 commands on the shared bus (the MicroSD may be in use by
  // another task).
  if (!bus_->lock(pdMS_TO_TICKS(500))) return;
  TFT_eSPI& tft = display_->tft();
  if (awake) {
    tft.writecommand(kSt7789SleepOut);
    bus_->unlock();
    delay(kSleepOutSettleMs);
    if (!bus_->lock(pdMS_TO_TICKS(500))) return;
    tft.writecommand(kSt7789DisplayOn);
  } else {
    tft.writecommand(kSt7789DisplayOff);
    tft.writecommand(kSt7789SleepIn);
  }
  bus_->unlock();
}

void PowerManager::setCpu(uint32_t mhz) {
  if (mhz == cpuMhz_) return;
  // 240 and 80 MHz both keep the APB at 80 MHz, so SPI, I2C, I2S, LEDC and
  // the UART keep their timing; Wi-Fi needs at least 80 MHz.
  if (setCpuFrequencyMhz(mhz)) cpuMhz_ = mhz;
}
