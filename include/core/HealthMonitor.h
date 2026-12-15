#pragma once

#include <Arduino.h>

#include "core/DiagReport.h"
#include "core/HealthPolicy.h"
#include "core/Psram.h"

struct Services;

// Stability guard for the whole firmware.
//
//  * Boot record in RTC memory (survives resets, not power loss): why the
//    board restarted, crashes in a row, how long the previous session ran
//    and which screen was open.
//  * Safe mode after health::kSafeModeStreak crashes in a row: Wi-Fi does not
//    connect by itself and the file journal is not replayed, the two boot
//    steps that touch the radio and the card before the user can act.
//    "Reiniciar" in Sistema leaves it.
//  * Task watchdog on the main loop (kWatchdogSeconds): a frozen interface
//    restarts and is logged instead of hanging forever.
//  * Memory watch: lowest free internal heap, one warning per level change.
//  * System log on the card (/T-EMBED-AI/LOGS/system.log, kLogLimitBytes,
//    one previous file kept): boots, crashes, memory warnings.
//  * The diagnostic report (core/DiagReport.h).
class HealthMonitor {
 public:
  static constexpr uint32_t kWatchdogSeconds = 30;
  static constexpr uint32_t kLogLimitBytes = 64 * 1024;
  static constexpr size_t kReportBytes = 4096;

  // First thing in setup(): reads the reset reason, the boot record and the
  // step where an interrupted previous boot stopped.
  void begin();
  // Boot progress: marks the step setup() is about to run (RTC memory and
  // serial).  finishBoot() clears it at the end of setup().
  void stage(const char* name);
  void finishBoot();
  // The step the previous boot never finished ("" when it finished).
  const char* interruptedStage() const { return interruptedStage_; }
  // Once the services exist (logs the boot when the card is mounted).
  void attach(Services& services);
  // End of setup(): the main loop joins the task watchdog.
  void startWatchdog();
  // Every loop.
  void tick();
  // AppManager, after each frame: time spent drawing and sending it.
  void noteFrame(uint32_t micros);
  // System, after putting the CC1101 to sleep at boot.
  void noteCc1101(bool responded) { cc1101_ = responded ? 1 : 0; }

  bool safeMode() const { return report_.safeMode; }
  const health::BootReport& boot() const { return report_; }
  health::MemoryLevel memoryLevel() const { return memory_; }
  uint32_t minFreeInternal() const { return minFreeInternal_; }
  uint32_t frames() const { return frames_; }
  uint32_t averageFrameUs() const { return averageFrameUs_; }
  uint32_t worstFrameUs() const { return worstFrameUs_; }

  PString report();
  // Writes the report to /T-EMBED-AI/LOGS/diagnostico-<data>.txt.
  bool saveReport(PString& savedPath);
  // Timestamped line in the system log and on the serial port.
  void log(const char* format, ...) __attribute__((format(printf, 2, 3)));

 private:
  void collect(diag::Snapshot& s, char* stamp, size_t stampCapacity, char* ip, size_t ipCapacity, char* wifiText,
               size_t wifiTextCapacity);
  void logBoot();
  void watchMemory();

  Services* services_{nullptr};
  health::BootReport report_{};
  bool bootLogged_{false};
  bool watchdog_{false};
  uint32_t lastHeartbeat_{0};
  uint32_t minFreeInternal_{0};
  health::MemoryLevel memory_{health::MemoryLevel::kOk};
  uint32_t frames_{0};
  uint32_t averageFrameUs_{0};
  uint32_t worstFrameUs_{0};
  int8_t cc1101_{-1};
  char interruptedStage_[health::kStageMax]{};
};
