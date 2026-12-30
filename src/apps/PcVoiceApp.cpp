#include "apps/PcVoiceApp.h"

#include "apps/UsbUi.h"
#include "core/AppManager.h"
#include "hardware/Microphone.h"
#include "hardware/Rgb.h"

using SendState = xfer::Sender::State;

namespace {
constexpr uint32_t kMinRecordingMs = 600;
constexpr uint32_t kExampleMs = 4000;

const char* const kExamples[] = {
    "“Abra o Chrome e pesquise receita de pão”",
    "“Entre no YouTube”",
    "“Abra a calculadora”",
    "“Coloque o volume em 30”",
    "“Pause a música”",
    "“Abra a pasta de downloads”",
};
constexpr uint8_t kExampleCount = sizeof(kExamples) / sizeof(kExamples[0]);

// The recognised speech in quotation marks, or nothing before it is known.
struct Quote {
  char text[256];
  explicit Quote(const char* heard) {
    text[0] = '\0';
    if (heard[0] != '\0') snprintf(text, sizeof(text), "“%s”", heard);
  }
};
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
  services_->rgb->setActivity(true, theme::kLedListening);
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
  services_->rgb->setActivity(true, theme::kLedAccent);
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
      const uint32_t example = (millis() - enteredAt_) / kExampleMs;
      if (example != shownExample_) {
        shownExample_ = example;
        invalidate();
      }
    }
  }
}

bool PcVoiceApp::animating() const {
  return stage_ == Stage::kRecording || stage_ == Stage::kWorking || mascot_.animating();
}

// ------------------------------------------------------------------ drawing

void PcVoiceApp::drawIdle(Gfx& gfx) {
  mascot_.setMood(Mascot::Mood::kIdle);
  switch (link()) {
    case LinkState::kUsbOff:
      mascot_.scene(gfx, "Ligar ao computador",
                    "Conecte o cabo USB. O Web Flasher só volta depois de reiniciar a placa.");
      gfx.hint("clique: ligar · botão: voltar");
      return;
    case LinkState::kNoCable:
      mascot_.scene(gfx, "Conecte o cabo USB", "Precisa ser um cabo de dados. Cabo só de carga não funciona.");
      break;
    case LinkState::kWrongProgram:
      mascot_.scene(gfx, "Feche o receptor de arquivos",
                    "O T-Embed PC também recebe arquivos: deixe só ele aberto no computador.");
      break;
    case LinkState::kNoAssistant:
      mascot_.scene(gfx, "Abra o T-Embed PC", "É o programa do computador. Baixe na página do Web Flasher.");
      break;
    case LinkState::kReady:
      mascot_.scene(gfx, "O que eu faço no PC?", kExamples[shownExample_ % kExampleCount]);
      gfx.hint("clique: falar · botão: voltar");
      return;
  }
  gfx.hint("botão: voltar");
}

void PcVoiceApp::drawRecording(Gfx& gfx) {
  const unsigned long seconds = mic_->elapsedMs() / 1000;
  char timer[32];
  snprintf(timer, sizeof(timer), "0:%02lu de 0:%02lu", seconds, static_cast<unsigned long>(Microphone::kMaxSeconds));
  mascot_.setMood(Mascot::Mood::kListening);
  mascot_.setLevel(mic_->level());
  mascot_.scene(gfx, "Ouvindo…", timer);
  gfx.hint("clique: enviar · botão: cancelar");
}

void PcVoiceApp::drawWorking(Gfx& gfx) {
  if (voice_.stage == voice::Stage::kConfirm && !answered_) {
    drawConfirm(gfx);
    return;
  }
  char title[48];
  snprintf(title, sizeof(title), "Enviando…");
  const Quote heard(voice_.heard);
  const char* detail = heard.text;
  Mascot::Mood mood = Mascot::Mood::kThinking;
  switch (voice_.stage) {
    case voice::Stage::kTranscribing:
      snprintf(title, sizeof(title), "Entendendo a sua fala…");
      if (voice_.detail[0] != '\0') detail = voice_.detail;
      break;
    case voice::Stage::kThinking:
      snprintf(title, sizeof(title), "Pensando no que fazer…");
      break;
    case voice::Stage::kConfirm:
      snprintf(title, sizeof(title), "Fazendo…");
      mood = Mascot::Mood::kWalking;
      break;
    case voice::Stage::kRunning:
      if (voice_.total > 1) {
        snprintf(title, sizeof(title), "Fazendo %u de %u…", voice_.step, voice_.total);
      } else {
        snprintf(title, sizeof(title), "Fazendo…");
      }
      detail = voice_.detail;
      mood = Mascot::Mood::kWalking;
      break;
    default:
      break;
  }
  mascot_.setMood(mood);
  mascot_.scene(gfx, title, detail);
  gfx.hint("botão: cancelar");
}

void PcVoiceApp::drawConfirm(Gfx& gfx) {
  constexpr int16_t cx = theme::kWidth / 2;
  constexpr int16_t kButtonWidth = 120;
  constexpr int16_t kButtonHeight = 28;
  const int16_t top = theme::kContentTop;
  gfx.text("Posso fazer isto?", cx, top + 8, Font::kTitle, theme::kText, TC_DATUM);
  const int16_t y = gfx.textBlock(voice_.detail, cx, top + 38, theme::kWidth - 32, Font::kBody, theme::kWarning, 2,
                                  TC_DATUM);
  gfx.textFit(Quote(voice_.heard).text, cx, y + 4, theme::kWidth - 32, Font::kSmall, theme::kTextFaint, TC_DATUM);
  const int16_t buttonY = theme::kHeight - theme::kHintHeight - kButtonHeight - 4;
  for (uint8_t i = 0; i < 2; ++i) {
    const bool yes = i == 1;
    const bool selected = yes == confirmYes_;
    const int16_t x = yes ? cx + 6 : cx - 6 - kButtonWidth;
    gfx.card(x, buttonY, kButtonWidth, kButtonHeight, selected ? theme::kAccent : theme::kSurface,
             selected ? theme::kAccent : theme::kBorder);
    gfx.text(yes ? "Fazer" : "Cancelar", x + kButtonWidth / 2,
             buttonY + (kButtonHeight - gfx.height(Font::kBold)) / 2, Font::kBold,
             selected ? theme::kAccentInk : theme::kTextMuted, TC_DATUM);
  }
  gfx.hint("gire: escolher · clique: confirmar");
}

void PcVoiceApp::drawResult(Gfx& gfx) {
  constexpr int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  mascot_.setMood(good_ ? Mascot::Mood::kHappy : Mascot::Mood::kError);
  mascot_.draw(gfx, cx, top + 46, 3);
  gfx.text(good_ ? "Pronto" : "Não deu", cx, top + 52, Font::kTitle, theme::kText, TC_DATUM);
  const int16_t y = gfx.textBlock(message_, cx, top + 79, theme::kWidth - 32, Font::kSmall, theme::kTextMuted, 2,
                                  TC_DATUM);
  gfx.textFit(Quote(voice_.heard).text, cx, y + 2, theme::kWidth - 32, Font::kSmall, theme::kTextFaint, TC_DATUM);
  gfx.hint("clique: falar de novo · botão: voltar");
}

void PcVoiceApp::draw(Gfx& gfx) {
  gfx.canvas().fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  switch (stage_) {
    case Stage::kIdle: drawIdle(gfx); break;
    case Stage::kRecording: drawRecording(gfx); break;
    case Stage::kWorking: drawWorking(gfx); break;
    case Stage::kResult: drawResult(gfx); break;
  }
}
