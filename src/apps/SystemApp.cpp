#include "apps/SystemApp.h"

#include <WiFi.h>
#include <esp_heap_caps.h>

#include "core/AppManager.h"
#include "core/HealthMonitor.h"
#include "core/PowerManager.h"
#include "core/Version.h"
#include "hardware/Battery.h"
#include "hardware/Diagnostics.h"
#include "services/FileOps.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"

namespace {

enum Row : uint16_t {
  kSaveReport,
  kRestart,
  kFirmware,
  kSafeMode,
  kLastReset,
  kInternal,
  kLargestBlock,
  kPsram,
  kMicroSd,
  kBattery,
  kCharge,
  kBatteryTemp,
  kWifi,
  kMac,
  kI2c,
  kScreen,
  kUptime,
  kChip,
  kRowCount,
};

constexpr uint32_t kRefreshMs = 1000;

}  // namespace

void SystemApp::onEnter() {
  list_.reset(kRowCount);
  confirmRestart_ = false;
}

bool SystemApp::handle(const InputEvent& event) {
  if (event.type == InputEventType::kPrimaryClick) {
    activate(list_.selected());
    return true;
  }
  if (list_.handle(event)) {
    confirmRestart_ = false;
    return true;
  }
  return false;
}

void SystemApp::tick() {
  if (restartAt_ != 0 && static_cast<int32_t>(millis() - restartAt_) >= 0) {
    // A software reset is a normal start: the crash streak (and safe mode)
    // ends here.
    ESP.restart();
  }
  // Values change on their own (memory, battery, uptime).
  if (millis() - lastRefresh_ >= kRefreshMs) {
    lastRefresh_ = millis();
    invalidate();
  }
}

void SystemApp::activate(uint16_t index) {
  if (index == kSaveReport) {
    PString path;
    if (services_->health != nullptr && services_->health->saveReport(path)) {
      char text[64];
      snprintf(text, sizeof(text), "Salvo em LOGS/%s", path.c_str() + path.rfind('/') + 1);
      services_->apps->toast(text, theme::kGood, 3500);
    } else {
      services_->apps->toast("MicroSD indisponível", theme::kError);
    }
  } else if (index == kRestart) {
    if (!confirmRestart_) {
      confirmRestart_ = true;  // second press restarts
      invalidate();
      return;
    }
    services_->apps->toast("Reiniciando…");
    restartAt_ = millis() + 400;  // let the toast show first
  }
}

void SystemApp::draw(Gfx& gfx) {
  list_.draw(gfx, theme::kContentTop + 2, theme::kContentHeight - 2,
             [this](uint16_t i, char* s, size_t n) {
               ListRow r;
               r.hasIcon = true;
               const Battery::Reading& b = services_->battery->reading();
               const I2cDiagnostics& i2c = services_->diagnostics->i2c();
               const HealthMonitor* health = services_->health;
               s[0] = '\0';
               switch (i) {
                 case kSaveReport:
                   r.title = "Salvar relatório de diagnóstico";
                   r.icon = Icon::kFile;
                   r.titleColor = theme::kAccent;
                   r.chevron = true;
                   break;
                 case kRestart:
                   r.icon = Icon::kPower;
                   if (confirmRestart_) {
                     r.title = "Pressione de novo para reiniciar";
                     r.titleColor = theme::kWarning;
                   } else {
                     r.title = health != nullptr && health->safeMode() ? "Reiniciar normalmente" : "Reiniciar";
                     r.titleColor = theme::kAccent;
                   }
                   r.chevron = true;
                   break;
                 case kFirmware:
                   r.title = "Firmware";
                   r.icon = Icon::kInfo;
                   snprintf(s, n, "v%s", kFirmwareVersion);
                   break;
                 case kSafeMode:
                   r.title = "Modo de segurança";
                   r.icon = Icon::kAlert;
                   if (health != nullptr && health->safeMode()) {
                     snprintf(s, n, "ativo · %u falhas seguidas", health->boot().crashStreak);
                     r.detailColor = theme::kWarning;
                   } else {
                     snprintf(s, n, "não");
                   }
                   break;
                 case kLastReset:
                   r.title = "Último reinício";
                   r.icon = Icon::kRefresh;
                   if (health != nullptr) {
                     snprintf(s, n, "%s", health::resetLabel(health->boot().reason));
                     if (health->boot().crashed) r.detailColor = theme::kWarning;
                   }
                   break;
                 case kInternal:
                   r.title = "Memória interna livre";
                   r.icon = Icon::kChip;
                   snprintf(s, n, "%u KB (mín. %u KB)",
                            static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                            static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024));
                   if (health != nullptr && health->memoryLevel() != health::MemoryLevel::kOk) {
                     r.detailColor = theme::kWarning;
                   }
                   break;
                 case kLargestBlock:
                   r.title = "Maior bloco interno";
                   r.icon = Icon::kChip;
                   snprintf(s, n, "%u KB",
                            static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
                   break;
                 case kPsram:
                   r.title = "PSRAM livre";
                   r.icon = Icon::kChip;
                   snprintf(s, n, "%u KB", static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
                   break;
                 case kMicroSd:
                   r.title = "MicroSD";
                   r.icon = Icon::kSd;
                   if (services_->files->available()) {
                     const uint64_t total = services_->files->totalBytes();
                     const uint64_t free = services_->files->freeBytes();
                     snprintf(s, n, "%llu / %llu MB", (total - free) / (1024ULL * 1024ULL),
                              total / (1024ULL * 1024ULL));
                   } else {
                     snprintf(s, n, "ausente");
                     r.detailColor = theme::kWarning;
                   }
                   break;
                 case kBattery:
                   r.title = "Bateria";
                   r.icon = Icon::kBattery;
                   if (b.valid) {
                     snprintf(s, n, "%u%%  %.2f V  %+d mA", b.percent, b.millivolts / 1000.0f, b.milliamps);
                   } else {
                     snprintf(s, n, "sem leitura");
                   }
                   break;
                 case kCharge:
                   r.title = "Carga";
                   r.icon = Icon::kPower;
                   snprintf(s, n, "%s%s", Battery::chargeLabel(b.charge), b.usbPower ? " · USB" : "");
                   break;
                 case kBatteryTemp:
                   r.title = "Temperatura da bateria";
                   r.icon = Icon::kGauge;
                   if (b.valid) snprintf(s, n, "%.1f °C", b.temperatureC);
                   break;
                 case kWifi:
                   r.title = "Wi-Fi";
                   r.icon = Icon::kWifi;
                   if (services_->wifi->connected()) {
                     snprintf(s, n, "%s  %ld dBm", services_->wifi->ipAddress().c_str(),
                              static_cast<long>(services_->wifi->rssi()));
                   } else {
                     snprintf(s, n, "%s", services_->wifi->stateLabel());
                   }
                   break;
                 case kMac:
                   r.title = "Endereço MAC";
                   r.icon = Icon::kWifi;
                   snprintf(s, n, "%s", WiFi.macAddress().c_str());
                   break;
                 case kI2c:
                   r.title = "I²C";
                   r.icon = Icon::kChip;
                   snprintf(s, n, "%u disp. · NFC %s · bat. %s", i2c.deviceCount, i2c.pn532 ? "ok" : "—",
                            i2c.bq27220 ? "ok" : "—");
                   break;
                 case kScreen:
                   r.title = "Tempo por quadro";
                   r.icon = Icon::kDisplay;
                   if (health != nullptr && health->frames() > 0) {
                     snprintf(s, n, "média %lu ms · pior %lu ms",
                              static_cast<unsigned long>((health->averageFrameUs() + 500) / 1000),
                              static_cast<unsigned long>((health->worstFrameUs() + 500) / 1000));
                   }
                   break;
                 case kUptime: {
                   r.title = "Ligado há";
                   r.icon = Icon::kClock;
                   health::formatDuration(millis() / 1000, s, n);
                   break;
                 }
                 case kChip:
                   r.title = "Chip";
                   r.icon = Icon::kChip;
                   snprintf(s, n, "%s rev %u · %u MHz", ESP.getChipModel(), ESP.getChipRevision(),
                            static_cast<unsigned>(getCpuFrequencyMhz()));
                   break;
               }
               r.detail = s[0] != '\0' ? s : nullptr;
               return r;
             });
}
