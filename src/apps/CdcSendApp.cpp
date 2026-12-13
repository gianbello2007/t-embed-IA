#include "apps/CdcSendApp.h"

#include "apps/UsbUi.h"
#include "core/AppManager.h"
#include "services/FileOps.h"
#include "ui/FilePicker.h"

using SendState = xfer::Sender::State;

void CdcSendApp::open(const char* path, uint32_t size) {
  path_.assign(path);
  size_ = size;
}

void CdcSendApp::onEnter() {
  started_ = false;
  status_ = UsbService::SendStatus();
  rate_ = 0;
  sheet_.close();
  if (usb_->active()) start();
}

void CdcSendApp::onExit() {
  if (started_ && !finished()) usb_->cancelSend();
  sheet_.close();
}

void CdcSendApp::start() {
  const char* error = nullptr;
  if (!usb_->startSend(path_.c_str(), error)) {
    services_->apps->toast(error != nullptr ? error : "Não foi possível enviar", theme::kError);
    return;
  }
  started_ = true;
  speedAt_ = millis();
  speedBytes_ = 0;
  status_ = usb_->sendStatus();
  invalidate();
}

bool CdcSendApp::finished() const {
  return status_.state == SendState::kDone || status_.state == SendState::kFailed ||
         status_.state == SendState::kCancelled;
}

bool CdcSendApp::handle(const InputEvent& event) {
  if (sheet_.isOpen()) {
    const int choice = sheet_.handle(event);
    if (choice == kActivate) {
      if (usbui::activate(*services_, *usb_)) start();
    } else if (choice == kStart) {
      start();
    } else if (choice == kCancel) {
      services_->apps->pop();
    }
    invalidate();
    return true;
  }
  switch (event.type) {
    case InputEventType::kPrimaryClick:
    case InputEventType::kPrimaryLongPress:
      if (!usb_->active()) {
        sheet_.open("Enviar ao computador");
        sheet_.add(kActivate, Icon::kUsb, "Ativar modo USB e enviar", "console volta ao reiniciar", theme::kAccent);
        sheet_.add(kCancel, Icon::kCross, "Cancelar");
        invalidate();
      } else if (!started_ || finished()) {
        if (started_ && status_.state != SendState::kDone) {
          start();  // try again
        } else {
          services_->apps->pop();
        }
      }
      return true;
    case InputEventType::kBackClick:
    case InputEventType::kBackLongPress:
      if (started_ && !finished()) {
        usb_->cancelSend();
        services_->apps->toast("Envio cancelado", theme::kTextMuted);
      }
      services_->apps->pop();
      return true;
    default:
      return true;
  }
}

void CdcSendApp::tick() {
  if (!started_) return;
  const UsbService::SendStatus next = usb_->sendStatus();
  const uint32_t now = millis();
  if (next.state == SendState::kSending && now - speedAt_ >= 500) {
    const float instant = (next.confirmed - speedBytes_) * 1000.0f / (now - speedAt_);
    rate_ = rate_ <= 0 ? instant : rate_ * 0.7f + instant * 0.3f;
    speedAt_ = now;
    speedBytes_ = next.confirmed;
  }
  status_ = next;
  invalidate();
}

bool CdcSendApp::animating() const {
  return (started_ && !finished()) || sheet_.animating();
}

void CdcSendApp::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);

  // File card.
  char size[24];
  FilePicker::formatSize(size_, size, sizeof(size));
  gfx.card(8, theme::kContentTop + 6, theme::kWidth - 16, 40, theme::kSurface, theme::kBorder);
  gfx.icon(Icon::kSend, 28, theme::kContentTop + 26, 18, theme::kAccent, theme::kSurface);
  gfx.textFit(paths::base(path_.c_str()), 46, theme::kContentTop + 10, theme::kWidth - 120, Font::kBold, theme::kText);
  gfx.textFit(path_.c_str(), 46, theme::kContentTop + 28, theme::kWidth - 120, Font::kSmall, theme::kTextFaint);
  gfx.text(size, theme::kWidth - 16, theme::kContentTop + 18, Font::kSmall, theme::kTextMuted, TR_DATUM);

  const int16_t top = theme::kContentTop + 54;
  char line[96];
  if (!usb_->active()) {
    gfx.text("O modo USB está desligado", 12, top, Font::kBold, theme::kText);
    gfx.textFit("Ao ativar, o console serial e o Web Flasher ficam indisponíveis até reiniciar.", 12, top + 20,
                theme::kWidth - 24, Font::kSmall, theme::kTextMuted);
    gfx.text("clique: ativar e enviar · botão: voltar", theme::kWidth / 2, theme::kHeight - 14, Font::kSmall,
             theme::kTextFaint, TC_DATUM);
    sheet_.draw(gfx);
    return;
  }

  const float progress = status_.size > 0 ? static_cast<float>(status_.confirmed) / status_.size : 0.0f;
  const char* hint = "botão: cancelar";
  switch (status_.state) {
    case SendState::kIdle:
    case SendState::kWaitingReceiver:
      gfx.spinner(22, top + 9, 7, theme::kAccent, theme::kBackground);
      gfx.text(usb_->receiverConnected() ? "Receptor conectado, oferecendo o arquivo…"
                                         : "Aguardando o receptor no computador",
               36, top, Font::kBold, theme::kText);
      gfx.text("No computador:", 12, top + 24, Font::kSmall, theme::kTextMuted);
      gfx.text("python tembed_receiver.py --pasta Recebidos", 12, top + 40, Font::kMono, theme::kAccent);
      gfx.textFit(usb_->mounted() ? "Nada é gravado lá sem o receptor aberto." : "Conecte o cabo USB ao computador.",
                  12, top + 60, theme::kWidth - 24, Font::kSmall, usb_->mounted() ? theme::kTextFaint : theme::kWarning);
      break;
    case SendState::kOffered:
      gfx.spinner(22, top + 9, 7, theme::kAccent, theme::kBackground);
      gfx.text("Oferecendo o arquivo ao receptor…", 36, top, Font::kBold, theme::kText);
      break;
    case SendState::kSending:
    case SendState::kEnding: {
      gfx.text(status_.state == SendState::kEnding ? "Conferindo no computador (CRC)…" : "Enviando…", 12, top,
               Font::kBold, theme::kText);
      gfx.progress(12, top + 24, theme::kWidth - 24, 10, progress, theme::kAccent, theme::kSurfaceHigh);
      char done[24];
      FilePicker::formatSize(status_.confirmed, done, sizeof(done));
      char speed[24];
      FilePicker::formatSize(static_cast<uint32_t>(rate_), speed, sizeof(speed));
      snprintf(line, sizeof(line), "%s de %s · %.0f%% · %s/s", done, size, progress * 100.0f, speed);
      gfx.text(line, 12, top + 42, Font::kSmall, theme::kText);
      if (status_.retries > 0) {
        snprintf(line, sizeof(line), "%u bloco%s reenviado%s", static_cast<unsigned>(status_.retries),
                 status_.retries == 1 ? "" : "s", status_.retries == 1 ? "" : "s");
        gfx.text(line, 12, top + 60, Font::kSmall, theme::kWarning);
      }
      break;
    }
    case SendState::kDone:
      gfx.icon(Icon::kCheck, 22, top + 9, 16, theme::kGood, theme::kBackground);
      gfx.text("Salvo no computador", 36, top, Font::kBold, theme::kText);
      snprintf(line, sizeof(line), "como \"%s\" · tamanho e CRC conferidos", status_.saved);
      gfx.textFit(line, 12, top + 24, theme::kWidth - 24, Font::kSmall, theme::kTextMuted);
      hint = "clique: fechar";
      break;
    case SendState::kFailed:
    case SendState::kCancelled:
      gfx.icon(Icon::kCross, 22, top + 9, 16, theme::kError, theme::kBackground);
      gfx.text(status_.state == SendState::kCancelled ? "Envio cancelado" : "O envio falhou", 36, top, Font::kBold,
               theme::kText);
      gfx.textFit(status_.error, 12, top + 24, theme::kWidth - 24, Font::kSmall, theme::kWarning);
      gfx.text("Nada fica pela metade no computador: o receptor apaga o parcial.", 12, top + 42, Font::kSmall,
               theme::kTextFaint);
      hint = "clique: tentar de novo · botão: fechar";
      break;
  }
  gfx.text(hint, theme::kWidth / 2, theme::kHeight - 14, Font::kSmall, theme::kTextFaint, TC_DATUM);
  sheet_.draw(gfx);
}
