#pragma once

#include <Arduino.h>

#include "hardware/Battery.h"
#include "services/WiFiService.h"

// Line-based maintenance console on the USB CDC port (115200 baud).
//
// Used by the Web Flasher's "Configurar Wi-Fi" panel and by any serial
// monitor.  Arguments may be wrapped in double quotes; inside quotes, \" and
// \\ escape a quote and a backslash.  Passwords are never echoed.
//
//   help
//   status
//   wifi list | wifi scan | wifi connect | wifi disconnect
//   wifi add "<ssid>" "<password>"
//   wifi forget "<ssid>"
//   battery
class SerialConsole {
 public:
  void begin(WiFiService& wifi, Battery& battery);
  void tick();

 private:
  static constexpr size_t kLineMax = 200;
  static constexpr uint8_t kMaxArgs = 4;

  void execute(char* line);
  void printStatus();
  void printScan();
  void printBattery();

  WiFiService* wifi_{nullptr};
  Battery* battery_{nullptr};
  char line_[kLineMax + 1]{};
  size_t length_{0};
  bool overflow_{false};
  bool scanWatch_{false};
  uint32_t scanRequestedAt_{0};
};
