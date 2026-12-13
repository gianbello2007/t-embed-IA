#pragma once

#include <Arduino.h>

#include "hardware/Battery.h"
#include "services/WiFiService.h"

class AiConfig;
class HealthMonitor;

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
//   diag                (diagnostic report: no passwords, keys or network names)
//   ai status | ai provider claude|gemini | ai model claude|gemini "<id>"
//   ai key claude|gemini "<key>" | ai forget claude|gemini
// API keys are never echoed; the line buffer is wiped after each command.
class SerialConsole {
 public:
  void begin(WiFiService& wifi, Battery& battery, AiConfig& ai);
  void setHealth(HealthMonitor* health) { health_ = health; }
  void tick();

 private:
  static constexpr size_t kLineMax = 320;
  static constexpr uint8_t kMaxArgs = 4;

  void execute(char* line);
  void printStatus();
  void printScan();
  void printBattery();
  void executeAi(int argc, char* argv[]);

  WiFiService* wifi_{nullptr};
  Battery* battery_{nullptr};
  AiConfig* ai_{nullptr};
  HealthMonitor* health_{nullptr};
  char line_[kLineMax + 1]{};
  size_t length_{0};
  bool overflow_{false};
  bool scanWatch_{false};
  uint32_t scanRequestedAt_{0};
};
