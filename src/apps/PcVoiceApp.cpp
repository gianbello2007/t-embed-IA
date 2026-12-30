#include "apps/PcVoiceApp.h"

#include "apps/UsbUi.h"
#include "core/AppManager.h"
#include "hardware/Microphone.h"
#include "hardware/Rgb.h"

using SendState = xfer::Sender::State;

namespace {
constexpr uint32_t kMinRecordingMs = 600;
constexpr uint32_t kExampleMs = 4000;
constexpr uint32_t kLedRecording = 0xE5534B;
constexpr uint32_t kLedWorking = 0xD97757;

const char* const kExamples[] = {
    "“Abra o Chrome e pesquise receita de pão”",
    "“Entre no YouTube”",
    "“Abra a calculadora”",
    "“Coloque o volume em 30”",
    "“Pause a música”",
    "“Abra a pasta de downloads”",
};
constexpr uint8_t kExampleCount = sizeof(kExamples) / sizeof(kExamples[0]);

int16_t hintY() {
  return theme::kHeight - 16;
}

void hint(Gfx& gfx, const char* text) {
  gfx.text(text, theme::kWidth / 2, hintY(), Font::kSmall, theme::kTextFaint, TC_DATUM);
}

// Centred paragraph of up to `rows` lines; returns the y below it.
int16_t paragraph(Gfx& gfx, const char* text, int16_t y, uint8_t rows, Font font, uint16_t color) {
  char line[128];
  size_t used = 0;
  const int16_t height = gfx.lineHeight(font);
  for (uint8_t row = 0; row < rows && text[used] != '\0'; ++row) {
    if (row + 1 == rows) {
      gfx.textFit(text + used, theme::kWidth / 2, y, theme::kWidth - 28, font, color, TC_DATUM);
      return y + height;
    }
    const size_t step = gfx.wrapLine(text + used, font, theme::kWidth - 28, line, sizeof(line));
    if (step == 0) break;
    gfx.text(line, theme::kWidth / 2, y, font, color, TC_DATUM);
    used += step;
    y += height;
  }
  return y;
}

void quote(Gfx& gfx, const char* heard, int16_t y, uint8_t rows) {
  if (heard[0] == '\0') return;
  char text[256];
  snprintf(text, sizeof(text), "“%s”", heard);
  paragraph(gfx, text, y, rows, Font::kSmall, theme::kTextMuted);
}
}  // namespace

void PcVoiceApp::begin(Microphone& mic, UsbService& usb) {
  mic_ = &mic;
  usb_ = &usb;
}

void PcVoiceApp::onEnter() {
  stage_ = Stage::kIdle;
  enteredAt_ = millis();
  shownLink_ = link();
}

void PcVoiceApp::onExit() {
  if (stage_ == Stage::kWorking) usb_->cancelVoice();
  if (stage_ == Stage::kRecording) mic_->release();
  services_->rgb->setActivity(false, 0);
  stage_ = Stage::kIdle;
}

PcVoiceApp::LinkState PcVoiceApp::link() const {
  if (!usb_->active()) return LinkState::kUsbOff;
  if (!usb_->mounted()) return LinkState::kNoCable;
  if (usb_->assistantConnected()) return LinkState::kReady;
  return usb_->receiverConnected() ? LinkState::kWrongProgram : LinkState::kNoAssistant;
}

void PcVoiceApp::record() {
  if (!mic_->start()) {
    finish(false, mic_->error());
    return;
  }
  stage_ = Stage::kRecording;
  services_->rgb->setActivity(true, kLedRecording);
  invalidate();
}

void PcVoiceApp::send() {
  mic_->stop();
  if (mic_->durationMs() < kMinRecordingMs) {
    mic_->release();
    finish(false, "Gravação curta demais.");
    return;
  }
  size_t bytes = 0;
  uint8_t* wav = mic_->detach(bytes);
  const char* error = nullptr;
  if (!usb_->startVoice(wav, bytes, error)) {
    finish(false, error);
    return;
  }
  sent_ = usb_->sendStatus();
  voice_ = voice::Status();
  confirmYes_ = false;
  answered_ = false;
  stage_ = Stage::kWorking;
  services_->rgb->setActivity(true, kLedWorking);
  invalidate();
}

void PcVoiceApp::finish(bool good, const char* message) {
  good_ = good;
  snprintf(message_, sizeof(message_), "%s", message);
  stage_ = Stage::kResult;
  services_->rgb->setActivity(false, 0);
  invalidate();
}

bool PcVoiceApp::handle(const InputEvent& event) {
  const bool press = event.type == InputEventType::kPrimaryClick;
  const bool back = event.type == InputEventType::kBackClick;
  switch (stage_) {
    case Stage::kIdle:
    case Stage::kResult:
      if (!press) return false;  // the user button closes the app
      if (link() == LinkState::kReady) {
        voice_ = voice::Status();
        record();
      } else if (link() == LinkState::kUsbOff) {
        usbui::activate(*services_, *usb_);
        stage_ = Stage::kIdle;
      } else {
        stage_ = Stage::kIdle;  // shows what is missing
      }
      invalidate();
      return true;
    case Stage::kRecording:
      if (press) {
        send();
      } else if (back) {
        mic_->release();
        services_->rgb->setActivity(false, 0);
        stage_ = Stage::kIdle;
        invalidate();
      } else {
        return event.type != InputEventType::kBackLongPress;
      }
      return true;
    case Stage::kWorking:
      if (voice_.stage == voice::Stage::kConfirm && !answered_) {
        if (event.type == InputEventType::kRotateClockwise) confirmYes_ = true;
        if (event.type == InputEventType::kRotateCounterClockwise) confirmYes_ = false;
        if (press) {
          answered_ = true;
          if (confirmYes_) {
            usb_->replyVoice(true);
          } else {
            usb_->cancelVoice();
            finish(false, "Cancelado.");
          }
        }
        invalidate();
      }
      if (back) {
        usb_->cancelVoice();
        finish(false, "Cancelado.");
        return true;
      }
      return event.type != InputEventType::kBackLongPress;
  }
  return false;
}

void PcVoiceApp::tick() {
  switch (stage_) {
    case Stage::kRecording:
      mic_->poll();
      if (!mic_->recording()) send();  // reached the 30 s limit
      return;
    case Stage::kWorking: {
      sent_ = usb_->sendStatus();
      if (sent_.state == SendState::kFailed || sent_.state == SendState::kCancelled) {
        finish(false, sent_.error);
        return;
      }
      const voice::Status next = usb_->voiceStatus();
      if (next.stage != voice_.stage) {
        answered_ = false;
        confirmYes_ = false;
      }
      voice_ = next;
      if (voice::finished(voice_.stage)) {
        finish(voice_.stage == voice::Stage::kDone, voice_.detail[0] != '\0' ? voice_.detail : "Cancelado.");
      }
      return;
    }
    default: {
      const LinkState now = link();
      if (now != shownLink_) {
        shownLink_ = now;
        invalidate();
      }
    }
  }
}

bool PcVoiceApp::animating() const {
  if (stage_ == Stage::kResult) return false;
  if (stage_ != Stage::kIdle) return true;
  return shownLink_ != LinkState::kUsbOff;  // examples and spinner
}

// ------------------------------------------------------------------ drawing

void PcVoiceApp::drawLink(Gfx& gfx, LinkState link) {
  const int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  const char* title = "";
  const char* text = "";
  const char* action = "botão: voltar";
  switch (link) {
    case LinkState::kUsbOff:
      title = "Ligar ao computador";
      text = "Conecte o cabo USB. A placa passa para o modo USB, e o Web Flasher só volta depois de reiniciar.";
      action = "clique: ligar · botão: voltar";
      break;
    case LinkState::kNoCable:
      title = "Conecte o cabo USB";
      text = "Use um cabo de dados, direto no computador. Cabo só de carga não funciona.";
      break;
    case LinkState::kWrongProgram:
      title = "Feche o receptor de arquivos";
      text = "Ele está usando a porta da placa. O T-Embed PC também recebe arquivos: abra só ele.";
      break;
    default:
      title = "Abra o T-Embed PC";
      text = "É o programa que executa os comandos no computador. Baixe na página do Web Flasher.";
      break;
  }
  if (link == LinkState::kUsbOff) {
    gfx.icon(Icon::kUsb, cx, top + 28, 30, theme::kAccent, theme::kBackground);
  } else {
    gfx.spinner(cx, top + 28, 13, theme::kAccent, theme::kBackground);
  }
  gfx.text(title, cx, top + 52, Font::kTitle, theme::kText, TC_DATUM);
  paragraph(gfx, text, top + 78, 3, Font::kSmall, theme::kTextMuted);
  hint(gfx, action);
}

void PcVoiceApp::drawIdle(Gfx& gfx) {
  auto& c = gfx.canvas();
  const int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  c.fillSmoothCircle(cx, top + 34, 26, theme::kAccentDim, theme::kBackground);
  gfx.icon(Icon::kMic, cx, top + 34, 26, theme::kAccent, theme::kAccentDim);
  gfx.text("O que eu faço no computador?", cx, top + 68, Font::kTitle, theme::kText, TC_DATUM);
  const uint8_t example = static_cast<uint8_t>(((millis() - enteredAt_) / kExampleMs) % kExampleCount);
  gfx.textFit(kExamples[example], cx, top + 94, theme::kWidth - 20, Font::kBody, theme::kTextMuted, TC_DATUM);
  hint(gfx, "clique: falar · botão: voltar");
}

void PcVoiceApp::drawRecording(Gfx& gfx) {
  auto& c = gfx.canvas();
  const int16_t cx = theme::kWidth / 2;
  const int16_t cy = theme::kContentTop + 50;
  const float pulse = 0.5f + 0.5f * sinf(millis() / 260.0f);
  const int16_t ring = 27 + static_cast<int16_t>(18 * mic_->level()) + static_cast<int16_t>(3 * pulse);
  c.fillSmoothCircle(cx, cy, ring, theme::kAccentDim, theme::kBackground);
  c.fillSmoothCircle(cx, cy, 24, theme::kAccent, theme::kAccentDim);
  gfx.icon(Icon::kMic, cx, cy, 26, theme::kAccentInk, theme::kAccent);
  char timer[16];
  snprintf(timer, sizeof(timer), "%lu s", static_cast<unsigned long>(mic_->elapsedMs() / 1000));
  gfx.text("Ouvindo…", cx, theme::kContentTop + 100, Font::kBold, theme::kText, TC_DATUM);
  gfx.text(timer, theme::kWidth - 12, theme::kContentTop + 6, Font::kSmall,
           mic_->elapsedMs() > 25000 ? theme::kWarning : theme::kTextFaint, TR_DATUM);
  hint(gfx, "clique: enviar · botão: cancelar");
}

void PcVoiceApp::drawWorking(Gfx& gfx) {
  if (voice_.stage == voice::Stage::kConfirm && !answered_) {
    drawConfirm(gfx);
    return;
  }
  const int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  char line[288];
  switch (voice_.stage) {
    case voice::Stage::kTranscribing:
      snprintf(line, sizeof(line), "%s", voice_.detail[0] != '\0' ? voice_.detail : "Entendendo a sua fala…");
      break;
    case voice::Stage::kThinking:
      snprintf(line, sizeof(line), "Pensando no que fazer…");
      break;
    case voice::Stage::kConfirm:
      snprintf(line, sizeof(line), "Fazendo…");
      break;
    case voice::Stage::kRunning:
      if (voice_.total > 1) {
        snprintf(line, sizeof(line), "%u de %u: %s", voice_.step, voice_.total, voice_.detail);
      } else {
        snprintf(line, sizeof(line), "%s", voice_.detail);
      }
      break;
    default:
      snprintf(line, sizeof(line), "Enviando para o computador…");
      break;
  }
  gfx.spinner(cx, top + 32, 16, theme::kAccent, theme::kBackground);
  const int16_t y = paragraph(gfx, line, top + 60, 2, Font::kBold, theme::kText);
  quote(gfx, voice_.heard, y + 6, 2);
  hint(gfx, "botão: cancelar");
}

void PcVoiceApp::drawConfirm(Gfx& gfx) {
  const int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  gfx.text("Posso fazer isto?", cx, top + 8, Font::kTitle, theme::kText, TC_DATUM);
  const int16_t y = paragraph(gfx, voice_.detail, top + 34, 3, Font::kBody, theme::kWarning);
  quote(gfx, voice_.heard, y + 2, 1);
  const int16_t w = 112;
  const int16_t buttonY = theme::kHeight - 34;
  for (uint8_t i = 0; i < 2; ++i) {
    const bool yes = i == 1;
    const bool selected = yes == confirmYes_;
    const int16_t x = yes ? cx + 6 : cx - 6 - w;
    gfx.card(x, buttonY, w, 26, selected ? theme::kAccent : theme::kSurface,
             selected ? theme::kAccent : theme::kBorder);
    gfx.text(yes ? "Fazer" : "Cancelar", x + w / 2, buttonY + 13 - gfx.lineHeight(Font::kBold) / 2, Font::kBold,
             selected ? theme::kAccentInk : theme::kTextMuted, TC_DATUM);
  }
}

void PcVoiceApp::drawResult(Gfx& gfx) {
  const int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  gfx.icon(good_ ? Icon::kCheck : Icon::kCross, cx, top + 26, 26, good_ ? theme::kGood : theme::kError,
           theme::kBackground);
  const int16_t y = paragraph(gfx, message_, top + 48, 3, Font::kBody, theme::kText);
  quote(gfx, voice_.heard, y + 4, 2);
  hint(gfx, "clique: falar de novo · botão: voltar");
}

void PcVoiceApp::draw(Gfx& gfx) {
  auto& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  switch (stage_) {
    case Stage::kIdle: {
      const LinkState now = link();
      if (now == LinkState::kReady) {
        drawIdle(gfx);
      } else {
        drawLink(gfx, now);
      }
      break;
    }
    case Stage::kRecording:
      drawRecording(gfx);
      break;
    case Stage::kWorking:
      drawWorking(gfx);
      break;
    case Stage::kResult:
      drawResult(gfx);
      break;
  }
}
