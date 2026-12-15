#include "core/HealthMonitor.h"

#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/task.h>
#include <stdarg.h>
#include <string.h>

#include "ai/AiConfig.h"
#include "core/App.h"
#include "core/AppManager.h"
#include "core/PowerManager.h"
#include "core/Services.h"
#include "core/Version.h"
#include "hardware/Battery.h"
#include "hardware/Diagnostics.h"
#include "hardware/Storage.h"
#include "services/FileOps.h"
#include "services/Settings.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"
#include "ui/Theme.h"

namespace {

// Survives panics, watchdog and software resets; random after power-on
// (health::valid() tells them apart).
RTC_NOINIT_ATTR health::BootRecord gBootRecord;
// Step of setup() in progress (health::markStage); "" once setup() ended.
RTC_NOINIT_ATTR health::StageRecord gBootStage;

constexpr const char* kLogFolder = "/T-EMBED-AI/LOGS";
constexpr const char* kLogPath = "/T-EMBED-AI/LOGS/system.log";
constexpr const char* kOldLogPath = "/T-EMBED-AI/LOGS/system-anterior.log";
constexpr uint32_t kHeartbeatMs = 1000;
// Background tasks whose stack margin the report shows (the main loop is
// measured directly).
const char* const kTaskNames[] = {"ai", "script", "usb-type", "usb-xfer"};

health::ResetKind resetKind(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON:
      return health::ResetKind::kPowerOn;
    case ESP_RST_EXT:
      return health::ResetKind::kExternal;
    case ESP_RST_SW:
      return health::ResetKind::kSoftware;
    case ESP_RST_PANIC:
      return health::ResetKind::kPanic;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return health::ResetKind::kWatchdog;
    case ESP_RST_BROWNOUT:
      return health::ResetKind::kBrownout;
    case ESP_RST_DEEPSLEEP:
      return health::ResetKind::kDeepSleep;
    default:
      return health::ResetKind::kUnknown;
  }
}

}  // namespace

void HealthMonitor::begin() {
  const health::ResetKind reason = resetKind(esp_reset_reason());
  const char* stopped = health::interruptedStage(gBootStage, reason);
  if (stopped != nullptr) {
    strncpy(interruptedStage_, stopped, sizeof(interruptedStage_) - 1);
    Serial.printf("Saúde: a inicialização anterior parou na etapa \"%s\" (%s)\n", interruptedStage_,
                  health::resetLabel(reason));
  }
  report_ = health::onBoot(gBootRecord, reason);
  minFreeInternal_ = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  Serial.printf("Saúde: último reinício: %s · falhas seguidas: %u · inicialização %lu desde que ligou\n",
                health::resetLabel(report_.reason), report_.crashStreak,
                static_cast<unsigned long>(report_.bootCount));
  if (report_.crashed && !report_.firstBoot) {
    char uptime[24];
    health::formatDuration(report_.previousUptimeS, uptime, sizeof(uptime));
    Serial.printf("Saúde: a sessão anterior caiu depois de %s na tela \"%s\"\n", uptime,
                  report_.previousApp[0] != '\0' ? report_.previousApp : "?");
  }
  if (report_.safeMode) {
    Serial.println("Saúde: MODO DE SEGURANÇA (Wi-Fi não conecta sozinho, diário de arquivos não é aplicado)");
  }
}

void HealthMonitor::stage(const char* name) {
  health::markStage(gBootStage, name);
  Serial.printf("Inicialização: %s\n", name);
}

void HealthMonitor::finishBoot() {
  health::clearStage(gBootStage);
}

void HealthMonitor::attach(Services& services) {
  services_ = &services;
}

void HealthMonitor::startWatchdog() {
  // Reconfigures the task watchdog (Arduino starts it at 5 s for the idle
  // task) and adds the loop task; Arduino's loop wrapper feeds it before each
  // loop() call.  Long synchronous work inside one loop (saving a large file)
  // feeds it itself.
  esp_task_wdt_init(kWatchdogSeconds, true);
  enableLoopWDT();
  watchdog_ = true;
  Serial.printf("Saúde: watchdog do loop ativo (%lu s)\n", static_cast<unsigned long>(kWatchdogSeconds));
}

void HealthMonitor::tick() {
  const uint32_t now = millis();
  if (now - lastHeartbeat_ < kHeartbeatMs) return;
  lastHeartbeat_ = now;

  const uint32_t freeInternal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (freeInternal < minFreeInternal_) minFreeInternal_ = freeInternal;
  const App* top = services_ != nullptr && services_->apps != nullptr ? services_->apps->top() : nullptr;
  health::heartbeat(gBootRecord, now / 1000, top != nullptr ? top->name() : "", freeInternal);

  if (!bootLogged_ && services_ != nullptr && services_->files != nullptr && services_->files->available()) {
    logBoot();
  }
  watchMemory();
}

void HealthMonitor::noteFrame(uint32_t micros) {
  ++frames_;
  // Exponential average over about 16 frames.
  averageFrameUs_ = averageFrameUs_ == 0 ? micros : averageFrameUs_ + (static_cast<int32_t>(micros - averageFrameUs_) / 16);
  if (micros > worstFrameUs_) worstFrameUs_ = micros;
}

void HealthMonitor::watchMemory() {
  const uint32_t freeInternal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  const uint32_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  const health::MemoryLevel level = health::classifyMemory(freeInternal, largest);
  if (level == memory_) return;
  const bool worse = static_cast<uint8_t>(level) > static_cast<uint8_t>(memory_);
  memory_ = level;
  log("memória interna %s: %lu bytes livres, maior bloco %lu", health::memoryLabel(level),
      static_cast<unsigned long>(freeInternal), static_cast<unsigned long>(largest));
  if (worse && services_ != nullptr && services_->apps != nullptr) {
    services_->apps->toast(level == health::MemoryLevel::kCritical ? "Memória quase esgotada: feche o que não usa"
                                                                   : "Memória interna baixa",
                           level == health::MemoryLevel::kCritical ? theme::kError : theme::kWarning, 3500);
  }
}

void HealthMonitor::logBoot() {
  bootLogged_ = true;
  services_->files->makeDirectory(kLogFolder);
  log("início v%s · último reinício: %s · falhas seguidas: %u%s", kFirmwareVersion,
      health::resetLabel(report_.reason), report_.crashStreak, report_.safeMode ? " · MODO DE SEGURANÇA" : "");
  if (report_.crashed && !report_.firstBoot) {
    char uptime[24];
    health::formatDuration(report_.previousUptimeS, uptime, sizeof(uptime));
    log("a sessão anterior caiu depois de %s na tela \"%s\" (memória interna mínima %lu bytes)", uptime,
        report_.previousApp[0] != '\0' ? report_.previousApp : "?",
        static_cast<unsigned long>(report_.previousMinFreeInternal));
  }
  if (interruptedStage_[0] != '\0') {
    log("a inicialização anterior parou na etapa \"%s\"", interruptedStage_);
  }
}

void HealthMonitor::log(const char* format, ...) {
  char message[200];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);

  char stamp[24] = "";
  if (services_ != nullptr && services_->clock != nullptr) services_->clock->formatStamp(stamp, sizeof(stamp));
  char line[240];
  const int length = snprintf(line, sizeof(line), "[%s] %s\n", stamp, message);
  if (length <= 0) return;
  const size_t bytes = min<size_t>(static_cast<size_t>(length), sizeof(line) - 1);
  Serial.printf("Saúde: %s", line);

  if (services_ == nullptr || services_->files == nullptr || !services_->files->available()) return;
  FileOps& files = *services_->files;
  DirEntry entry;
  if (files.stat(kLogPath, entry) && health::shouldRotateLog(entry.size, bytes, kLogLimitBytes)) {
    files.removeFile(kOldLogPath);
    files.rename(kLogPath, kOldLogPath);
  }
  files.appendText(kLogPath, line, bytes);
}

void HealthMonitor::collect(diag::Snapshot& s, char* stamp, size_t stampCapacity, char* ip, size_t ipCapacity,
                            char* wifiText, size_t wifiTextCapacity) {
  s.firmware = kFirmwareVersion;
  s.chip = ESP.getChipModel();
  s.chipRevision = ESP.getChipRevision();
  s.cpuMhz = getCpuFrequencyMhz();
  s.uptimeS = millis() / 1000;
  s.boot = report_;

  s.freeInternal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  s.minFreeInternal = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  s.largestInternal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  s.totalInternal = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
  s.totalPsram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
  if (s.totalPsram > 0) {
    s.freePsram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    s.minFreePsram = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
    s.largestPsram = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  }
  // In ESP-IDF stack depths are bytes.
  s.tasks[0].name = "loop";
  s.tasks[0].present = true;
  s.tasks[0].freeBytes = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
  s.taskCount = 1;
  for (const char* name : kTaskNames) {
    if (s.taskCount >= diag::Snapshot::kMaxTasks) break;
    TaskHandle_t handle = xTaskGetHandle(name);
    diag::TaskStack& t = s.tasks[s.taskCount++];
    t.name = name;
    t.present = handle != nullptr;
    t.freeBytes = handle != nullptr ? static_cast<uint32_t>(uxTaskGetStackHighWaterMark(handle)) : 0;
  }

  s.frames = frames_;
  s.averageFrameUs = averageFrameUs_;
  s.worstFrameUs = worstFrameUs_;
  s.cc1101 = cc1101_;
  if (services_ == nullptr) return;
  const Services& sv = *services_;

  s.screen = sv.power != nullptr ? power::screenLabel(sv.power->screen()) : "ligada";
  if (sv.clock != nullptr && sv.clock->valid()) {
    sv.clock->formatStamp(stamp, stampCapacity);
    s.clockValid = true;
    s.stamp = stamp;
  }

  if (sv.files != nullptr && sv.files->available()) {
    s.sdMounted = true;
    s.sdTotal = sv.files->totalBytes();
    s.sdFree = sv.files->freeBytes();
  } else if (sv.storage != nullptr) {
    s.sdError = sv.storage->lastError();
  }

  if (sv.battery != nullptr) {
    const Battery::Reading& b = sv.battery->reading();
    s.gaugePresent = b.gaugePresent;
    s.batteryValid = b.valid;
    s.batteryPercent = b.percent;
    s.batteryMillivolts = b.millivolts;
    s.batteryMilliamps = b.milliamps;
    s.batteryTenthsC = static_cast<int16_t>(b.temperatureC * 10.0f + (b.temperatureC < 0 ? -0.5f : 0.5f));
    s.charge = Battery::chargeLabel(b.charge);
    s.usbPower = b.usbPower;
  }
  if (sv.settings != nullptr) s.powerSave = sv.settings->data().powerSave;

  if (sv.wifi != nullptr) {
    s.wifiState = sv.wifi->stateLabel();
    s.wifiConnected = sv.wifi->connected();
    s.knownNetworks = sv.wifi->knownCount();
    s.wifiDrops = sv.wifi->dropCount();
    if (sv.wifi->lastReason() != 0) s.wifiLastReason = wifi::reasonLabel(sv.wifi->lastReason());
    // Scan, saved network, attempts and advice; no network name.
    if (sv.wifi->formatDiag(wifiText, wifiTextCapacity, false) > 0) s.wifiDetail = wifiText;
    if (s.wifiConnected) {
      s.wifiRssi = sv.wifi->rssi();
      snprintf(ip, ipCapacity, "%s", sv.wifi->ipAddress().c_str());
      s.localIp = ip;
    }
  }
  if (sv.aiConfig != nullptr) {
    s.aiProvider = AiConfig::providerName(sv.aiConfig->prefs().provider);
    s.claudeKey = sv.aiConfig->hasKey(AiProviderId::kClaude);
    s.geminiKey = sv.aiConfig->hasKey(AiProviderId::kGemini);
  }
  if (sv.diagnostics != nullptr) {
    const I2cDiagnostics& i2c = sv.diagnostics->i2c();
    s.i2cDevices = i2c.deviceCount;
    s.pn532 = i2c.pn532;
    s.bq27220 = i2c.bq27220;
    s.bq25896 = i2c.bq25896;
  }
}

PString HealthMonitor::report() {
  diag::Snapshot snapshot;
  char stamp[24] = "";
  char ip[20] = "";
  char wifiText[768] = "";
  collect(snapshot, stamp, sizeof(stamp), ip, sizeof(ip), wifiText, sizeof(wifiText));
  PString text;
  text.resize(kReportBytes);
  const size_t length = diag::format(snapshot, &text[0], text.size());
  text.resize(length);
  return text;
}

bool HealthMonitor::saveReport(PString& savedPath) {
  if (services_ == nullptr || services_->files == nullptr || !services_->files->available()) return false;
  FileOps& files = *services_->files;
  files.makeDirectory(kLogFolder);
  char name[48];
  if (services_->clock != nullptr && services_->clock->valid()) {
    const time_t now = time(nullptr);
    struct tm local;
    localtime_r(&now, &local);
    strftime(name, sizeof(name), "diagnostico-%Y%m%d-%H%M.txt", &local);
  } else {
    snprintf(name, sizeof(name), "diagnostico-boot%lu-%lus.txt", static_cast<unsigned long>(report_.bootCount),
             static_cast<unsigned long>(millis() / 1000));
  }
  savedPath = files.uniqueName(kLogFolder, name);
  const PString text = report();
  if (!files.writeText(savedPath.c_str(), text.data(), text.size())) return false;
  log("relatório de diagnóstico salvo em %s", savedPath.c_str());
  return true;
}
