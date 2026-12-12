#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "core/Event.h"
#include "hardware/Battery.h"
#include "hardware/Diagnostics.h"
#include "hardware/Display.h"
#include "hardware/Storage.h"
#include "services/WiFiService.h"

// Phase 1 launcher and diagnostic pages.  Every frame is composed in a PSRAM
// sprite and pushed in one transfer, so periodic refreshes do not flicker.
// Step 2 (visual identity) replaces this screen with the themed UI.
class HomeScreen {
 public:
  enum class Page : uint8_t { kLauncher, kSystem, kStorage, kNetwork, kBattery, kHardware };

  struct Services {
    const Storage* storage;
    const Diagnostics* diagnostics;
    WiFiService* wifi;
    const Battery* battery;
  };

  void begin(Display& display, const Services& services);
  void handle(const InputEvent& event);
  void refresh();

 private:
  TFT_eSPI& canvas();
  void present();
  void drawLauncher();
  void drawSystem();
  void drawStorage();
  void drawNetwork();
  void drawBattery();
  void drawHardware();
  void drawHeader(const char* title, const char* detail);
  void drawFooter(const char* text);
  void drawStatusDot(int16_t x, int16_t y, bool active);
  void drawBatteryBadge(int16_t rightX, int16_t y);

  Display* display_{nullptr};
  TFT_eSprite* sprite_{nullptr};
  Services services_{};
  Page page_{Page::kLauncher};
  uint8_t selected_{0};
  uint8_t networkScroll_{0};
};
