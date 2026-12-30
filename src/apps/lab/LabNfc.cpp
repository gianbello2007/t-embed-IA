#include "apps/HardwareLabApp.h"

#include "core/AppManager.h"
#include "hardware/Diagnostics.h"
#include "hardware/Pn532.h"

void LabNfcScreen::onEnter() {
  hasCard_ = false;
  cardsRead_ = 0;
  services_->nfc->start();
}

void LabNfcScreen::onExit() {
  services_->nfc->stop();  // RF field off
}

bool LabNfcScreen::handle(const InputEvent& event) {
  if (event.type != InputEventType::kPrimaryClick) return false;
  // Restart: a hard reset recovers a PN532 left in a bad state.
  hasCard_ = false;
  services_->nfc->hardReset();
  return true;
}

void LabNfcScreen::tick() {
  Pn532& nfc = *services_->nfc;
  nfc.poll();
  pn532::TypeACard card;
  if (nfc.takeCard(card)) {
    const bool same = hasCard_ && card.uidLength == card_.uidLength && memcmp(card.uid, card_.uid, card.uidLength) == 0;
    if (!same || millis() - cardAt_ > 3000) ++cardsRead_;
    card_ = card;
    hasCard_ = true;
    cardAt_ = millis();
  }
}

void LabNfcScreen::draw(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  Pn532& nfc = *services_->nfc;
  char sub[64];
  const pn532::Firmware& fw = nfc.firmware();
  switch (nfc.state()) {
    case Pn532::State::kOff:
    case Pn532::State::kStarting:
      snprintf(sub, sizeof(sub), "iniciando…");
      break;
    case Pn532::State::kError:
      snprintf(sub, sizeof(sub), "%s", nfc.error());
      break;
    default:
      snprintf(sub, sizeof(sub), "PN532 firmware %u.%u · I²C · %s", fw.version, fw.revision,
               fw.ic == 0x32 ? "chip confirmado" : "chip inesperado");
      break;
  }
  const bool error = nfc.state() == Pn532::State::kError;
  labui::header(gfx, Icon::kNfc, "NFC 13,56 MHz", sub, error ? theme::kError : theme::kAccent);
  const int16_t top = theme::kContentTop + 46;

  if (error) {
    gfx.textFit(services_->diagnostics->i2c().pn532 ? "O PN532 apareceu no I²C na inicialização, mas não respondeu agora."
                                                   : "O PN532 não apareceu no I²C na inicialização.",
                12, top + 8, theme::kWidth - 24, Font::kSmall, theme::kTextMuted);
    labui::hint(gfx, "clique: reiniciar o PN532");
    return;
  }

  const bool fresh = hasCard_ && millis() - cardAt_ < 1500;
  if (!hasCard_) {
    // Waves while scanning.
    const uint32_t t = millis();
    const int16_t cx = theme::kWidth / 2, cy = top + 26;
    c.setViewport(0, top - 2, theme::kWidth, 62, false);
    for (int i = 0; i < 3; ++i) {
      const int16_t r = static_cast<int16_t>(8 + ((t / 20 + i * 18) % 54));
      c.drawCircle(cx, cy, r, r < 40 ? theme::kAccentDim : theme::kBorder);
    }
    c.fillSmoothCircle(cx, cy, 6, theme::kAccent);
    c.resetViewport();
    gfx.text("Aproxime um cartão ou etiqueta", cx, top + 60, Font::kBody, theme::kText, TC_DATUM);
    labui::hint(gfx, "só identifica o cartão; nada é lido nem gravado");
    return;
  }

  char uid[40];
  pn532::formatUid(card_, uid, sizeof(uid));
  gfx.textFit(uid, theme::kWidth / 2, top - 2, theme::kWidth - 20, Font::kTitle, fresh ? theme::kGood : theme::kText,
              TC_DATUM);
  int16_t y = top + 26;
  labui::row(gfx, y, "Tipo provável", pn532::cardType(card_));
  y += 15;
  char text[48];
  snprintf(text, sizeof(text), "%u bytes", card_.uidLength);
  labui::row(gfx, y, "UID", text);
  y += 15;
  snprintf(text, sizeof(text), "ATQA %04X · SAK %02X", card_.atqa, card_.sak);
  labui::row(gfx, y, "Resposta", text);
  y += 15;
  snprintf(text, sizeof(text), "%lu (há %lu s)", static_cast<unsigned long>(cardsRead_),
           static_cast<unsigned long>((millis() - cardAt_) / 1000));
  labui::row(gfx, y, "Leituras", text);
  labui::hint(gfx, fresh ? "cartão no campo" : "aproxime outro cartão · clique: reiniciar");
}
