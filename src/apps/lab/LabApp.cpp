#include "apps/HardwareLabApp.h"

#include "core/AppManager.h"
#include "hardware/Diagnostics.h"
#include "hardware/Microphone.h"
#include "hardware/Storage.h"

// ---------------------------------------------------------------- helpers

namespace labui {

void header(Gfx& gfx, Icon icon, const char* title, const char* subtitle, uint16_t accent) {
  const int16_t y = theme::kContentTop + 4;
  gfx.card(6, y, theme::kWidth - 12, 36, theme::kSurface, theme::kBorder);
  gfx.icon(icon, 24, y + 18, 18, accent, theme::kSurface);
  gfx.textFit(title, 42, y + 3, theme::kWidth - 58, Font::kBold, theme::kText);
  if (subtitle != nullptr) gfx.textFit(subtitle, 42, y + 19, theme::kWidth - 58, Font::kSmall, theme::kTextMuted);
}

void hint(Gfx& gfx, const char* text) {
  gfx.textFit(text, theme::kWidth / 2, theme::kHeight - 14, theme::kWidth - 16, Font::kSmall, theme::kTextFaint,
              TC_DATUM);
}

void row(Gfx& gfx, int16_t y, const char* label, const char* value, uint16_t valueColor) {
  gfx.textFit(label, 12, y, 130, Font::kSmall, theme::kTextMuted);
  gfx.textFit(value, theme::kWidth - 12, y, theme::kWidth - 150, Font::kSmall,
              valueColor != 0 ? valueColor : theme::kText, TR_DATUM);
}

void meter(Gfx& gfx, int16_t x, int16_t y, int16_t w, int16_t h, float level, float peak, uint16_t color) {
  TFT_eSprite& c = gfx.canvas();
  c.fillRoundRect(x, y, w, h, h / 2, theme::kSurfaceHigh);
  level = constrain(level, 0.0f, 1.0f);
  peak = constrain(peak, 0.0f, 1.0f);
  const int16_t fill = static_cast<int16_t>(w * level);
  if (fill > 2) c.fillRoundRect(x, y, fill, h, h / 2, level > 0.9f ? theme::kError : color);
  const int16_t px = x + static_cast<int16_t>((w - 2) * peak);
  if (peak > 0.01f) c.fillRect(px, y - 2, 2, h + 4, theme::kText);
}

}  // namespace labui

// ---------------------------------------------------------------- menu

namespace {
enum Row : uint8_t {
  kDisplay,
  kInput,
  kLeds,
  kMic,
  kSpeaker,
  kNfc,
  kCc1101,
  kNrf24,
  kIr,
  kBattery,
  kSd,
  kRowCount
};
}  // namespace

void HardwareLabApp::onEnter() {
  list_.reset(kRowCount);
}

void HardwareLabApp::onExit() {
  // The microphone test keeps its recording for the speaker test while the
  // Lab is open; free the buffer (about 1 MB of PSRAM) on the way out.
  if (!services_->mic->recording()) services_->mic->release();
}

void HardwareLabApp::onResume() {
  invalidate();
}

bool HardwareLabApp::handle(const InputEvent& event) {
  if (list_.handle(event)) return true;
  if (event.type != InputEventType::kPrimaryClick) return false;
  App* screens[kRowCount] = {&display_, &input_, &leds_,   &mic_,     &speaker_, &nfc_,
                             &cc1101_,  &nrf24_, &ir_,     &battery_, &sd_};
  services_->apps->push(screens[list_.selected()]);
  return true;
}

void HardwareLabApp::draw(Gfx& gfx) {
  const I2cDiagnostics& i2c = services_->diagnostics->i2c();
  const Battery::Reading& b = services_->battery->reading();
  list_.draw(gfx, theme::kContentTop + 2, theme::kContentHeight - 2, [&](uint16_t i, char* s, size_t n) {
    ListRow r;
    r.hasIcon = true;
    r.chevron = true;
    s[0] = '\0';
    switch (i) {
      case kDisplay:
        r.title = "Display";
        r.icon = Icon::kSystem;
        snprintf(s, n, "ST7789 320×170");
        break;
      case kInput:
        r.title = "Encoder e botões";
        r.icon = Icon::kKeyboard;
        break;
      case kLeds:
        r.title = "LEDs RGB";
        r.icon = Icon::kAi;
        snprintf(s, n, "8 × WS2812");
        break;
      case kMic:
        r.title = "Microfone";
        r.icon = Icon::kMic;
        snprintf(s, n, "PDM 16 kHz");
        break;
      case kSpeaker:
        r.title = "Alto-falante";
        r.icon = Icon::kPlay;
        snprintf(s, n, "MAX98357A");
        break;
      case kNfc:
        r.title = "NFC";
        r.icon = Icon::kSend;
        snprintf(s, n, "PN532 %s", i2c.pn532 ? "no I²C" : "ausente");
        if (!i2c.pn532) r.detailColor = theme::kWarning;
        break;
      case kCc1101:
        r.title = "CC1101 Sub-GHz";
        r.icon = Icon::kWifi;
        snprintf(s, n, "só recepção");
        break;
      case kNrf24:
        r.title = "nRF24 2,4 GHz";
        r.icon = Icon::kWifi;
        snprintf(s, n, "opcional");
        r.detailColor = theme::kTextFaint;
        break;
      case kIr:
        r.title = "Infravermelho";
        r.icon = Icon::kSend;
        break;
      case kBattery:
        r.title = "Bateria";
        r.icon = Icon::kBattery;
        if (b.valid) {
          snprintf(s, n, "%u%% · %.2f V", b.percent, b.millivolts / 1000.0f);
        } else {
          snprintf(s, n, "%s", i2c.bq27220 ? "sem leitura" : "medidor ausente");
          r.detailColor = theme::kWarning;
        }
        break;
      case kSd:
        r.title = "MicroSD";
        r.icon = Icon::kSd;
        if (services_->storage->isMounted()) {
          snprintf(s, n, "%.1f GB", services_->storage->totalBytes() / 1e9);
        } else {
          snprintf(s, n, "não montado");
          r.detailColor = theme::kWarning;
        }
        break;
    }
    r.detail = s[0] != '\0' ? s : nullptr;
    return r;
  });
}
