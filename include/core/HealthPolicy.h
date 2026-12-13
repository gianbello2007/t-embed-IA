#pragma once

#include <stddef.h>
#include <stdint.h>

// Pure decisions behind HealthMonitor (no Arduino, tested on the computer by
// tests/host/test_health.cpp): how a reset is classified, when consecutive
// crashes switch the next boot to safe mode, how low memory is graded and
// when the system log rotates.
namespace health {

enum class ResetKind : uint8_t {
  kUnknown,
  kPowerOn,
  kExternal,   // reset pin / RST button
  kSoftware,   // esp_restart(): "Reiniciar" in the UI, USB mode switch
  kPanic,      // exception, abort(), assert
  kWatchdog,   // interrupt, task or other watchdog
  kBrownout,   // supply dropped (weak battery under Wi-Fi load)
  kDeepSleep,
  kUsb,        // reset by the USB peripheral (flashing tools)
};

const char* resetLabel(ResetKind kind);
// Panic, watchdog and brownout count as crashes; everything else is a normal
// start.
bool isCrash(ResetKind kind);

constexpr uint32_t kRecordMagic = 0x54454D42;  // "TEMB"
constexpr uint8_t kSafeModeStreak = 3;         // crashes in a row before safe mode
constexpr uint32_t kStableAfterS = 60;         // uptime that clears the streak
constexpr size_t kAppNameMax = 24;

// Kept in RTC memory that survives resets but not power loss.  The checksum
// tells a record written by this firmware from the random contents RTC RAM
// has after power-on.
struct BootRecord {
  uint32_t magic;
  uint32_t bootCount;            // boots since power-on
  uint8_t crashStreak;           // crashes in a row before kStableAfterS
  uint8_t stable;                // this session reached kStableAfterS
  uint8_t reserved[2];
  uint32_t lastUptimeS;          // heartbeat of the running session
  uint32_t lastMinFreeInternal;  // lowest free internal heap seen (bytes)
  char lastApp[kAppNameMax];     // screen on top at the last heartbeat
  uint32_t checksum;
};

uint32_t checksum(const BootRecord& record);
bool valid(const BootRecord& record);
void seal(BootRecord& record);

struct BootReport {
  ResetKind reason{ResetKind::kUnknown};
  bool firstBoot{true};       // no valid record: power-on, new firmware or lost RTC RAM
  bool crashed{false};        // this boot follows a crash
  bool safeMode{false};       // kSafeModeStreak crashes in a row
  uint8_t crashStreak{0};
  uint32_t bootCount{1};
  // The previous session, when the record survived.
  uint32_t previousUptimeS{0};
  uint32_t previousMinFreeInternal{0};
  char previousApp[kAppNameMax]{};
};

// Updates the record for this boot and decides on safe mode.
BootReport onBoot(BootRecord& record, ResetKind reason);
// Once per second from the main loop.  After kStableAfterS the crash streak
// is cleared, so a crash an hour later starts counting from one again.
void heartbeat(BootRecord& record, uint32_t uptimeS, const char* app, uint32_t freeInternal);

enum class MemoryLevel : uint8_t { kOk, kLow, kCritical };
// Internal RAM (not PSRAM) is what Wi-Fi, TLS and FreeRTOS need.
constexpr uint32_t kLowFreeBytes = 24 * 1024;
constexpr uint32_t kLowBlockBytes = 10 * 1024;
constexpr uint32_t kCriticalFreeBytes = 12 * 1024;
constexpr uint32_t kCriticalBlockBytes = 4 * 1024;
MemoryLevel classifyMemory(uint32_t freeInternal, uint32_t largestInternalBlock);
const char* memoryLabel(MemoryLevel level);

// The system log is kept under `limitBytes`: rotate (current -> old) when
// appending would cross it.
bool shouldRotateLog(uint32_t currentBytes, uint32_t appendBytes, uint32_t limitBytes);

// "1 h 02 min", "3 min 05 s", "42 s".
void formatDuration(uint32_t seconds, char* out, size_t capacity);

// Boot progress, also in RTC memory.  System marks each step of setup()
// before running it and clears the mark when setup() ends, so after a crash
// or a hang (watchdog) during boot the next start can say which step never
// finished, on the screen, without a serial cable.
constexpr uint32_t kStageMagic = 0x54535447;  // "TSTG"
constexpr size_t kStageMax = 28;

struct StageRecord {
  uint32_t magic;
  char stage[kStageMax];  // "" once setup() finished
  uint32_t checksum;
};

bool stageValid(const StageRecord& record);
// Copies `stage` (cut at a UTF-8 character boundary) and seals the record.
void markStage(StageRecord& record, const char* stage);
// setup() reached its end.
void clearStage(StageRecord& record);
// The step the previous boot never finished, or nullptr: the record is
// garbage (power-on), setup() ended, or this start is a power-on reset (the
// previous boot did not stop by itself).
const char* interruptedStage(const StageRecord& record, ResetKind reason);

}  // namespace health
