#include "apps/SystemApp.h"

#include <WiFi.h>
#include <esp_heap_caps.h>

#include "core/Version.h"
#include "hardware/Battery.h"
#include "hardware/Diagnostics.h"
#include "hardware/Storage.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"

namespace {
constexpr uint16_t kRows = 12;
}

void SystemApp::onEnter() {
  list_.reset(kRows);
}

bool SystemApp::handle(const InputEvent& event) {
  return list_.handle(event);
}

void SystemApp::draw(Gfx& gfx) {
  list_.draw(gfx, theme::kContentTop + 2, theme::kContentHeight - 2,
             [this](uint16_t i, char* s, size_t n) {
               ListRow r;
               const Battery::Reading& b = services_->battery->reading();
               const I2cDiagnostics& i2c = services_->diagnostics->i2c();
               switch (i) {
                 case 0:
                   r.title = "Firmware";
                   snprintf(s, n, "v%s", kFirmwareVersion);
                   break;
                 case 1:
                   r.title = "Memória interna livre";
                   snprintf(s, n, "%u KB", ESP.getFreeHeap() / 1024);
                   break;
                 case 2:
                   r.title = "PSRAM livre";
                   snprintf(s, n, "%u KB", heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
                   break;
                 case 3:
                   r.title = "MicroSD";
                   if (services_->storage->isMounted()) {
                     snprintf(s, n, "%llu / %llu MB",
                              services_->storage->usedBytes() / (1024ULL * 1024ULL),
                              services_->storage->totalBytes() / (1024ULL * 1024ULL));
                   } else {
                     snprintf(s, n, "%s", services_->storage->lastError());
                     r.detailColor = theme::kWarning;
                   }
                   break;
                 case 4:
                   r.title = "Bateria";
                   if (b.valid) {
                     snprintf(s, n, "%u%%  %.2f V  %+d mA", b.percent, b.millivolts / 1000.0f,
                              b.milliamps);
                   } else {
                     snprintf(s, n, "sem leitura");
                   }
                   break;
                 case 5:
                   r.title = "Carga";
                   snprintf(s, n, "%s%s", Battery::chargeLabel(b.charge),
                            b.usbPower ? " · USB" : "");
                   break;
                 case 6:
                   r.title = "Temperatura da bateria";
                   if (b.valid) snprintf(s, n, "%.1f °C", b.temperatureC);
                   break;
                 case 7:
                   r.title = "Wi-Fi";
                   if (services_->wifi->connected()) {
                     snprintf(s, n, "%s  %ld dBm", services_->wifi->ipAddress().c_str(),
                              static_cast<long>(services_->wifi->rssi()));
                   } else {
                     snprintf(s, n, "%s", services_->wifi->stateLabel());
                   }
                   break;
                 case 8:
                   r.title = "Endereço MAC";
                   snprintf(s, n, "%s", WiFi.macAddress().c_str());
                   break;
                 case 9:
                   r.title = "I²C";
                   snprintf(s, n, "%u disp. · NFC %s · bat. %s", i2c.deviceCount,
                            i2c.pn532 ? "ok" : "—", i2c.bq27220 ? "ok" : "—");
                   break;
                 case 10:
                   r.title = "Ligado há";
                   snprintf(s, n, "%lu min", millis() / 60000UL);
                   break;
                 case 11:
                   r.title = "Chip";
                   snprintf(s, n, "%s rev %u · %u MHz", ESP.getChipModel(), ESP.getChipRevision(),
                            ESP.getCpuFreqMHz());
                   break;
               }
               r.detail = s;
               return r;
             });
}
