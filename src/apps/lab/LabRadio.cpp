#include "apps/HardwareLabApp.h"

#include "core/AppManager.h"
#include "hardware/Cc1101.h"
#include "hardware/Nrf24.h"

// ================================================================ CC1101

namespace {
enum CcRow : uint8_t { kBand, kReceive, kProbe, kCcRows };
constexpr float kRssiFloor = -110.0f;
constexpr float kRssiTop = -30.0f;

float rssiLevel(float dbm) {
  return constrain((dbm - kRssiFloor) / (kRssiTop - kRssiFloor), 0.0f, 1.0f);
}
}  // namespace

void LabCc1101Screen::onEnter() {
  list_.reset(kCcRows);
  receiving_ = false;
  rssi_ = rssiPeak_ = -120;
  for (float& h : history_) h = -120;
  historyIndex_ = 0;
  probe();
}

void LabCc1101Screen::onExit() {
  services_->cc1101->sleep();
  receiving_ = false;
}

void LabCc1101Screen::probe() {
  Cc1101& radio = *services_->cc1101;
  const Cc1101::Info info = radio.probe();
  probed_ = true;
  responded_ = info.responded;
  partnum_ = info.partnum;
  version_ = info.version;
  marcState_ = info.marcState;
  receiving_ = false;
}

void LabCc1101Screen::toggleReceive() {
  Cc1101& radio = *services_->cc1101;
  if (receiving_) {
    radio.sleep();
    receiving_ = false;
    return;
  }
  if (!radio.startReceiving(band_)) {
    services_->apps->toast(radio.error(), theme::kError);
    return;
  }
  receiving_ = true;
  rssiPeak_ = -120;
  lastRead_ = 0;
}

bool LabCc1101Screen::handle(const InputEvent& event) {
  if (list_.handle(event)) return true;
  if (event.type != InputEventType::kPrimaryClick) return false;
  switch (list_.selected()) {
    case kBand:
      band_ = (band_ + 1) % radio::kBandCount;
      if (receiving_) {
        receiving_ = false;
        toggleReceive();  // restart at the new frequency
      }
      break;
    case kReceive:
      toggleReceive();
      break;
    case kProbe:
      probe();
      break;
  }
  return true;
}

void LabCc1101Screen::tick() {
  if (!receiving_ || millis() - lastRead_ < 50) return;
  lastRead_ = millis();
  float dbm = -120;
  uint8_t state = 0;
  if (services_->cc1101->readRssi(dbm, state)) {
    rssi_ = dbm;
    marcState_ = state;
    rssiPeak_ = max(dbm, rssiPeak_ - 0.3f);
    history_[historyIndex_] = dbm;
    historyIndex_ = static_cast<uint8_t>((historyIndex_ + 1) % 80);
  }
}

bool LabCc1101Screen::animating() const {
  return receiving_ || list_.animating();
}

void LabCc1101Screen::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  char sub[72];
  if (!probed_) {
    snprintf(sub, sizeof(sub), "verificando…");
  } else if (responded_) {
    snprintf(sub, sizeof(sub), "respondeu · versão 0x%02X · %s", version_, radio::cc1101StateName(marcState_));
  } else {
    snprintf(sub, sizeof(sub), "%s (0x%02X/0x%02X)", services_->cc1101->error(), partnum_, version_);
  }
  labui::header(gfx, Icon::kWifi, "CC1101 · só recepção", sub, responded_ ? theme::kGood : theme::kError);

  // RF level panel.
  const int16_t py = theme::kContentTop + 44;
  gfx.card(6, py, theme::kWidth - 12, 38, theme::kSurface, theme::kBorder);
  char text[32];
  if (receiving_) {
    snprintf(text, sizeof(text), "%.0f dBm", rssi_);
    gfx.text(text, 14, py + 6, Font::kTitle, theme::kText);
    const int16_t gx = 120, gw = theme::kWidth - gx - 14, gh = 26;
    for (uint8_t i = 0; i < 80; ++i) {
      const float v = rssiLevel(history_[(historyIndex_ + i) % 80]);
      const int16_t bh = static_cast<int16_t>(gh * v);
      const int16_t x = gx + i * gw / 80;
      if (bh > 0) c.drawFastVLine(x, py + 6 + gh - bh, bh, v > 0.6f ? theme::kWarning : theme::kAccent);
    }
    const int16_t peakY = py + 6 + gh - static_cast<int16_t>(gh * rssiLevel(rssiPeak_));
    c.drawFastHLine(gx, peakY, gw, theme::kTextFaint);
  } else {
    gfx.text("Recepção desligada", 14, py + 4, Font::kBody, theme::kTextMuted);
    gfx.text("este firmware não transmite pelo CC1101", 14, py + 21, Font::kSmall, theme::kTextFaint);
  }

  list_.draw(gfx, py + 42, theme::kHeight - (py + 42), [&](uint16_t i, char* s, size_t n) {
    ListRow r;
    s[0] = '\0';
    switch (i) {
      case kBand:
        r.title = "Faixa (antena)";
        snprintf(s, n, "%s", radio::cc1101Band(band_).label);
        break;
      case kReceive:
        r.title = receiving_ ? "Parar a medição" : "Medir o nível de RF";
        if (!responded_) r.titleColor = theme::kTextFaint;
        break;
      case kProbe:
        r.title = "Reiniciar e identificar";
        break;
    }
    r.detail = s[0] != '\0' ? s : nullptr;
    return r;
  });
}

// ================================================================ nRF24

namespace {
enum NrfAction { kProbeNow = 1, kCancel };

void hexRow(Gfx& gfx, int16_t y, const char* label, uint8_t value, const char* expected) {
  char text[40];
  snprintf(text, sizeof(text), "0x%02X  (padrão %s)", value, expected);
  labui::row(gfx, y, label, text);
}
}  // namespace

void LabNrf24Screen::onEnter() {
  probed_ = false;
  sheet_.close();
}

bool LabNrf24Screen::handle(const InputEvent& event) {
  const int chosen = sheet_.handle(event);
  if (chosen != Sheet::kIgnored) {
    if (chosen == kProbeNow) {
      result_ = services_->nrf24->probe();
      probed_ = true;
    }
    return true;
  }
  if (event.type != InputEventType::kPrimaryClick) return false;
  sheet_.open("Sondar nRF24 nos pinos 43 e 44?");
  sheet_.add(kProbeNow, Icon::kCheck, "Sondar agora", "CE fica desligado");
  sheet_.add(kCancel, Icon::kCross, "Cancelar");
  return true;
}

void LabNrf24Screen::draw(Gfx& gfx) {
  const radio::Nrf24Verdict verdict = radio::nrf24Classify(result_);
  const bool present = probed_ && verdict == radio::Nrf24Verdict::kPresent;
  labui::header(gfx, Icon::kWifi, "nRF24L01+ (módulo externo)",
                probed_ ? radio::nrf24VerdictText(verdict) : "não sondado",
                !probed_ ? theme::kTextMuted : present ? theme::kGood : theme::kWarning);
  int16_t y = theme::kContentTop + 46;
  if (!probed_) {
    gfx.textFit("A LilyGO trata o nRF24 como expansão opcional: confira se o módulo está", 12, y, theme::kWidth - 24,
                Font::kSmall, theme::kTextMuted);
    gfx.textFit("encaixado. Os pinos 43/44 também servem à UART externa: desconecte-a.", 12, y + 15,
                theme::kWidth - 24, Font::kSmall, theme::kTextMuted);
    gfx.textFit("A sonda lê registradores e liga o modo de espera; nada é transmitido.", 12, y + 30,
                theme::kWidth - 24, Font::kSmall, theme::kTextMuted);
    labui::hint(gfx, "apertar: sondar");
  } else {
    if (services_->nrf24->error()[0] != '\0') {
      labui::row(gfx, y, "Erro", services_->nrf24->error(), theme::kError);
      y += 15;
    }
    hexRow(gfx, y, "STATUS", result_.status, "0E");
    y += 14;
    hexRow(gfx, y, "CONFIG", result_.config, "08");
    y += 14;
    hexRow(gfx, y, "SETUP_AW", result_.setupAw, "03");
    y += 14;
    hexRow(gfx, y, "RF_CH", result_.rfChannel, "02");
    y += 14;
    labui::row(gfx, y, "Escrita e leitura", result_.roundTrip ? "conferem" : "falhou",
               result_.roundTrip ? theme::kGood : theme::kError);
    y += 14;
    labui::row(gfx, y, "Ligar (standby)", result_.powerUp ? "ok, desligado de novo" : "não confirmado",
               result_.powerUp ? theme::kGood : theme::kWarning);
    labui::hint(gfx, "apertar: sondar de novo");
  }
  sheet_.draw(gfx);
}
