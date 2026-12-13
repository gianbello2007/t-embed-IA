#include "core/HealthPolicy.h"

#include <stdio.h>
#include <string.h>

namespace health {

const char* resetLabel(ResetKind kind) {
  switch (kind) {
    case ResetKind::kPowerOn:
      return "ligada";
    case ResetKind::kExternal:
      return "botão de reset";
    case ResetKind::kSoftware:
      return "reinício pelo sistema";
    case ResetKind::kPanic:
      return "falha (pânico)";
    case ResetKind::kWatchdog:
      return "travamento (watchdog)";
    case ResetKind::kBrownout:
      return "queda de tensão";
    case ResetKind::kDeepSleep:
      return "saída do sono profundo";
    case ResetKind::kUsb:
      return "reset pela USB";
    case ResetKind::kUnknown:
      break;
  }
  return "desconhecido";
}

bool isCrash(ResetKind kind) {
  return kind == ResetKind::kPanic || kind == ResetKind::kWatchdog || kind == ResetKind::kBrownout;
}

uint32_t checksum(const BootRecord& record) {
  // FNV-1a over every byte before the checksum field.
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&record);
  const size_t length = offsetof(BootRecord, checksum);
  uint32_t hash = 2166136261u;
  for (size_t i = 0; i < length; ++i) {
    hash ^= bytes[i];
    hash *= 16777619u;
  }
  return hash;
}

bool valid(const BootRecord& record) {
  return record.magic == kRecordMagic && record.checksum == checksum(record) &&
         record.lastApp[kAppNameMax - 1] == '\0';
}

void seal(BootRecord& record) {
  record.magic = kRecordMagic;
  record.checksum = checksum(record);
}

BootReport onBoot(BootRecord& record, ResetKind reason) {
  BootReport report;
  report.reason = reason;
  const bool survived = valid(record) && reason != ResetKind::kPowerOn;
  if (!survived) {
    memset(&record, 0, sizeof(record));
    record.bootCount = 1;
    report.firstBoot = true;
  } else {
    report.firstBoot = false;
    report.previousUptimeS = record.lastUptimeS;
    report.previousMinFreeInternal = record.lastMinFreeInternal;
    memcpy(report.previousApp, record.lastApp, kAppNameMax);
    report.previousApp[kAppNameMax - 1] = '\0';
    if (record.bootCount < UINT32_MAX) ++record.bootCount;
  }

  report.crashed = isCrash(reason);
  if (report.crashed) {
    // A crash after a stable session starts a new streak.
    if (!survived || record.stable) record.crashStreak = 0;
    if (record.crashStreak < UINT8_MAX) ++record.crashStreak;
  } else {
    record.crashStreak = 0;
  }
  report.crashStreak = record.crashStreak;
  report.safeMode = record.crashStreak >= kSafeModeStreak;
  report.bootCount = record.bootCount;

  record.stable = 0;
  record.lastUptimeS = 0;
  record.lastMinFreeInternal = 0;
  memset(record.lastApp, 0, sizeof(record.lastApp));
  seal(record);
  return report;
}

void heartbeat(BootRecord& record, uint32_t uptimeS, const char* app, uint32_t freeInternal) {
  record.lastUptimeS = uptimeS;
  if (record.lastMinFreeInternal == 0 || freeInternal < record.lastMinFreeInternal) {
    record.lastMinFreeInternal = freeInternal;
  }
  memset(record.lastApp, 0, sizeof(record.lastApp));
  if (app != nullptr) strncpy(record.lastApp, app, kAppNameMax - 1);
  if (!record.stable && uptimeS >= kStableAfterS) {
    record.stable = 1;
    record.crashStreak = 0;
  }
  seal(record);
}

MemoryLevel classifyMemory(uint32_t freeInternal, uint32_t largestInternalBlock) {
  if (freeInternal < kCriticalFreeBytes || largestInternalBlock < kCriticalBlockBytes) {
    return MemoryLevel::kCritical;
  }
  if (freeInternal < kLowFreeBytes || largestInternalBlock < kLowBlockBytes) {
    return MemoryLevel::kLow;
  }
  return MemoryLevel::kOk;
}

const char* memoryLabel(MemoryLevel level) {
  switch (level) {
    case MemoryLevel::kOk:
      return "normal";
    case MemoryLevel::kLow:
      return "baixa";
    case MemoryLevel::kCritical:
      return "crítica";
  }
  return "";
}

bool shouldRotateLog(uint32_t currentBytes, uint32_t appendBytes, uint32_t limitBytes) {
  return currentBytes > 0 && static_cast<uint64_t>(currentBytes) + appendBytes > limitBytes;
}

void formatDuration(uint32_t seconds, char* out, size_t capacity) {
  if (capacity == 0) return;
  const uint32_t hours = seconds / 3600;
  const uint32_t minutes = (seconds / 60) % 60;
  const uint32_t secs = seconds % 60;
  if (hours > 0) {
    snprintf(out, capacity, "%lu h %02lu min", static_cast<unsigned long>(hours),
             static_cast<unsigned long>(minutes));
  } else if (minutes > 0) {
    snprintf(out, capacity, "%lu min %02lu s", static_cast<unsigned long>(minutes),
             static_cast<unsigned long>(secs));
  } else {
    snprintf(out, capacity, "%lu s", static_cast<unsigned long>(secs));
  }
}

namespace {
uint32_t stageChecksum(const StageRecord& record) {
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&record);
  const size_t length = offsetof(StageRecord, checksum);
  uint32_t hash = 2166136261u;
  for (size_t i = 0; i < length; ++i) {
    hash ^= bytes[i];
    hash *= 16777619u;
  }
  return hash;
}
}  // namespace

bool stageValid(const StageRecord& record) {
  return record.magic == kStageMagic && record.checksum == stageChecksum(record) &&
         memchr(record.stage, '\0', kStageMax) != nullptr;
}

void markStage(StageRecord& record, const char* stage) {
  memset(record.stage, 0, kStageMax);
  size_t length = stage == nullptr ? 0 : strlen(stage);
  if (length > kStageMax - 1) {
    length = kStageMax - 1;
    // Never end on half of a multi-byte character.
    while (length > 0 && (static_cast<uint8_t>(stage[length]) & 0xC0) == 0x80) --length;
  }
  if (length > 0) memcpy(record.stage, stage, length);
  record.magic = kStageMagic;
  record.checksum = stageChecksum(record);
}

void clearStage(StageRecord& record) { markStage(record, ""); }

const char* interruptedStage(const StageRecord& record, ResetKind reason) {
  if (reason == ResetKind::kPowerOn || !stageValid(record) || record.stage[0] == '\0') return nullptr;
  return record.stage;
}

}  // namespace health
