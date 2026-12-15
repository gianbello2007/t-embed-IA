#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/HealthPolicy.h"

// The text diagnostic report (System → "Salvar relatório", terminal `diag`,
// serial console `diag`).  HealthMonitor fills a Snapshot from the live
// services; format() only turns it into text, so it is tested on the
// computer (tests/host/test_health.cpp).
//
// The report is meant to be shared when asking for help: it carries no
// passwords, API keys, network names or MAC address.
namespace diag {

struct TaskStack {
  const char* name{""};
  bool present{false};
  uint32_t freeBytes{0};  // high-water mark: least free stack ever
};

struct Snapshot {
  // Firmware and chip.
  const char* firmware{""};
  const char* chip{""};
  uint8_t chipRevision{0};
  uint32_t cpuMhz{0};
  uint32_t uptimeS{0};
  bool clockValid{false};
  const char* stamp{""};  // "2026-12-13 14:05" when the clock is set

  // Boot.
  health::BootReport boot{};

  // Memory (bytes).
  uint32_t freeInternal{0};
  uint32_t minFreeInternal{0};
  uint32_t largestInternal{0};
  uint32_t totalInternal{0};
  uint32_t freePsram{0};
  uint32_t minFreePsram{0};
  uint32_t largestPsram{0};
  uint32_t totalPsram{0};
  static constexpr uint8_t kMaxTasks = 8;
  TaskStack tasks[kMaxTasks]{};
  uint8_t taskCount{0};

  // Screen.
  const char* screen{""};
  uint32_t frames{0};
  uint32_t averageFrameUs{0};
  uint32_t worstFrameUs{0};

  // MicroSD.
  bool sdMounted{false};
  const char* sdError{""};
  uint64_t sdTotal{0};
  uint64_t sdFree{0};

  // Power.
  bool gaugePresent{false};
  bool batteryValid{false};
  uint8_t batteryPercent{0};
  uint16_t batteryMillivolts{0};
  int16_t batteryMilliamps{0};
  int16_t batteryTenthsC{0};
  const char* charge{""};
  bool usbPower{false};
  bool powerSave{false};

  // Network and AI (no names, keys or addresses beyond the local IP).
  const char* wifiState{""};
  bool wifiConnected{false};
  int32_t wifiRssi{0};
  const char* localIp{""};
  uint8_t knownNetworks{0};
  uint16_t wifiDrops{0};          // connections lost since boot
  const char* wifiLastReason{""};  // last failure or drop, "" when none
  const char* wifiDetail{""};      // WiFiService::formatDiag() lines, no network name
  const char* aiProvider{""};
  bool claudeKey{false};
  bool geminiKey{false};

  // Buses.
  uint8_t i2cDevices{0};
  bool pn532{false};
  bool bq27220{false};
  bool bq25896{false};
  int8_t cc1101{-1};  // -1 not checked, 0 no answer, 1 answered at boot
};

// Writes the report into `out` (always NUL-terminated, never past
// `capacity`).  Returns the length written; a report cut short ends with
// "[relatório cortado]".
size_t format(const Snapshot& s, char* out, size_t capacity);

// "512 B", "12,5 KB", "7,6 MB", "29,8 GB" (pt-BR decimal comma).
void formatBytes(uint64_t bytes, char* out, size_t capacity);

}  // namespace diag
