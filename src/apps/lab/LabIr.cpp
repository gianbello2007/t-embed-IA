#include "apps/HardwareLabApp.h"

#include "core/AppManager.h"
#include "hardware/IrTransceiver.h"

namespace {
enum IrAction { kSend = 1, kConfirmSend, kClear, kCancelSend };
}  // namespace

void LabIrScreen::onEnter() {
  hasFrame_ = false;
  pulseCount_ = 0;
  lastDecoded_ = false;
  lastAt_ = 0;
  confirming_ = false;
  sheet_.close();
  services_->ir->startReceiving();
}

void LabIrScreen::onExit() {
  services_->ir->stopReceiving();
  sheet_.close();
}

void LabIrScreen::openActions() {
  confirming_ = false;
  sheet_.open("Infravermelho");
  if (hasFrame_) {
    char detail[28];
    snprintf(detail, sizeof(detail), "%s %02X", ir::protocolName(frame_.protocol), frame_.command);
    sheet_.add(kSend, Icon::kSend, "Reenviar o último código", detail);
  }
  sheet_.add(kClear, Icon::kTrash, "Limpar");
}

bool LabIrScreen::handle(const InputEvent& event) {
  const int chosen = sheet_.handle(event);
  if (chosen != Sheet::kIgnored) {
    if (chosen == kSend) {
      // Second step: say what is about to happen before the LED lights.
      confirming_ = true;
      sheet_.open("Use só em aparelhos seus");
      char detail[28];
      snprintf(detail, sizeof(detail), "end. %X cmd %X", frame_.address, frame_.command);
      sheet_.add(kConfirmSend, Icon::kCheck, "Enviar uma vez", detail);
      sheet_.add(kCancelSend, Icon::kCross, "Cancelar");
    } else if (chosen == kConfirmSend) {
      confirming_ = false;
      if (services_->ir->send(frame_)) {
        ++sent_;
        services_->apps->toast("Código enviado", theme::kGood);
      } else {
        services_->apps->toast("Este código não pode ser enviado", theme::kError);
      }
    } else if (chosen == kClear) {
      hasFrame_ = false;
      pulseCount_ = 0;
      lastAt_ = 0;
    } else {
      confirming_ = false;
    }
    return true;
  }
  if (event.type != InputEventType::kPrimaryClick) return false;
  openActions();
  return true;
}

void LabIrScreen::tick() {
  IrTransceiver& ir = *services_->ir;
  if (!ir.tick()) return;
  const IrTransceiver::Capture& cap = ir.last();
  lastAt_ = cap.at;
  pulseCount_ = cap.count;
  memcpy(pulses_, cap.pulses, cap.count * sizeof(uint16_t));
  lastDecoded_ = cap.frame.protocol != ir::Protocol::kUnknown;
  if (lastDecoded_ && !cap.frame.repeat) {
    frame_ = cap.frame;
    hasFrame_ = true;
  }
}

void LabIrScreen::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  char sub[64];
  snprintf(sub, sizeof(sub), "receptor ligado · %lu quadros · %lu enviados",
           static_cast<unsigned long>(services_->ir->framesSeen()), static_cast<unsigned long>(sent_));
  labui::header(gfx, Icon::kSend, "Infravermelho 38 kHz", sub, theme::kAccent);
  const int16_t top = theme::kContentTop + 46;
  const bool fresh = lastAt_ != 0 && millis() - lastAt_ < 600;

  if (lastAt_ == 0) {
    gfx.text("Aponte um controle remoto para a placa", theme::kWidth / 2, top + 18, Font::kBody, theme::kText,
             TC_DATUM);
    gfx.text("e aperte um botão", theme::kWidth / 2, top + 40, Font::kSmall, theme::kTextMuted, TC_DATUM);
    labui::hint(gfx, "decodifica NEC, Samsung e Sony; outros aparecem como pulsos");
  } else {
    // Pulse timeline of the last capture (marks up, spaces down).
    const int16_t gx = 12, gw = theme::kWidth - 24, gy = top, gh = 18;
    uint32_t total = 0;
    for (uint16_t i = 0; i < pulseCount_; ++i) total += pulses_[i];
    if (total > 0) {
      uint32_t t = 0;
      for (uint16_t i = 0; i < pulseCount_; ++i) {
        const int16_t x0 = gx + static_cast<int16_t>(static_cast<uint64_t>(t) * gw / total);
        t += pulses_[i];
        const int16_t x1 = gx + static_cast<int16_t>(static_cast<uint64_t>(t) * gw / total);
        if (i % 2 == 0) c.fillRect(x0, gy, max<int16_t>(1, x1 - x0), gh, fresh ? theme::kAccent : theme::kAccentDim);
      }
    }
    c.drawFastHLine(gx, gy + gh, gw, theme::kBorder);
    int16_t y = gy + gh + 8;
    char text[48];
    if (lastDecoded_) {
      const ir::Frame& f = hasFrame_ ? frame_ : services_->ir->last().frame;
      labui::row(gfx, y, "Protocolo", ir::protocolName(f.protocol), theme::kGood);
      y += 15;
      snprintf(text, sizeof(text), "0x%X", f.address);
      labui::row(gfx, y, "Endereço", text);
      y += 15;
      snprintf(text, sizeof(text), "0x%X%s", f.command, services_->ir->last().frame.repeat ? " (repetição)" : "");
      labui::row(gfx, y, "Comando", text);
      y += 15;
      snprintf(text, sizeof(text), "%u bits · %u pulsos", f.bits, pulseCount_);
      labui::row(gfx, y, "Quadro", text);
    } else {
      labui::row(gfx, y, "Protocolo", "não reconhecido", theme::kWarning);
      y += 15;
      snprintf(text, sizeof(text), "%u pulsos · %.1f ms", pulseCount_, total / 1000.0f);
      labui::row(gfx, y, "Captura", text);
      y += 15;
      if (pulseCount_ >= 2) {
        snprintf(text, sizeof(text), "%u / %u µs", pulses_[0], pulses_[1]);
        labui::row(gfx, y, "Início (marca/espaço)", text);
      }
    }
    labui::hint(gfx, hasFrame_ ? "apertar: reenviar (com confirmação) ou limpar" : "apertar: limpar");
  }
  sheet_.draw(gfx);
}
