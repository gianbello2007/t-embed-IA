#include "apps/VoiceApp.h"

#include "ai/AiService.h"
#include "core/AppManager.h"
#include "hardware/Microphone.h"
#include "hardware/Rgb.h"

void VoiceApp::begin(AiService& ai, Microphone& mic) {
  ai_ = &ai;
  mic_ = &mic;
}

void VoiceApp::open(Done done) {
  done_ = std::move(done);
}

void VoiceApp::onEnter() {
  message_.clear();
  if (mic_->start()) {
    stage_ = Stage::kRecording;
    services_->rgb->setActivity(true, 0xE5534B);
  } else {
    fail(mic_->error());
  }
}

void VoiceApp::onExit() {
  if (stage_ == Stage::kTranscribing) ai_->cancel();
  mic_->release();
  services_->rgb->setActivity(false, 0);
}

void VoiceApp::fail(const char* message) {
  stage_ = Stage::kFailed;
  message_.assign(message);
  services_->rgb->setActivity(false, 0);
}

void VoiceApp::transcribe() {
  mic_->stop();
  services_->rgb->setActivity(false, 0);
  if (mic_->durationMs() < 600) {
    fail("Gravação curta demais. Clique para tentar de novo.");
    return;
  }
  if (!ai_->startTranscription(mic_->wav(), mic_->wavBytes())) {
    fail(ai_->reply().error.c_str());
    ai_->acknowledge();
    return;
  }
  stage_ = Stage::kTranscribing;
  services_->rgb->setActivity(true, 0x6EA8E6);
}

bool VoiceApp::handle(const InputEvent& event) {
  if (event.type == InputEventType::kPrimaryClick) {
    if (stage_ == Stage::kRecording) {
      transcribe();
    } else if (stage_ == Stage::kFailed) {
      onEnter();  // record again
    }
    return true;
  }
  return false;  // back closes (onExit cancels and frees the buffer)
}

void VoiceApp::tick() {
  if (stage_ == Stage::kRecording) {
    mic_->poll();
    if (!mic_->recording()) transcribe();  // reached the 30 s limit
    return;
  }
  if (stage_ == Stage::kTranscribing && ai_->finished()) {
    const AiReply& reply = ai_->reply();
    if (!reply.error.empty()) {
      fail(reply.error.c_str());
      ai_->acknowledge();
      return;
    }
    PString text = reply.text;
    ai_->acknowledge();
    services_->rgb->setActivity(false, 0);
    if (text.empty()) {
      fail("Nenhuma fala reconhecida. Clique para tentar de novo.");
      return;
    }
    Done done = done_;
    stage_ = Stage::kFailed;  // so onExit does not cancel anything
    services_->apps->pop();
    if (done) done(text);
  }
}

void VoiceApp::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  const int16_t cx = theme::kWidth / 2;
  const int16_t cy = 74;
  const float pulse = 0.5f + 0.5f * sinf(millis() / 260.0f);

  if (stage_ == Stage::kRecording) {
    const float level = mic_->level();
    const int16_t ring = 26 + static_cast<int16_t>(18 * level) + static_cast<int16_t>(3 * pulse);
    c.fillSmoothCircle(cx, cy, ring, theme::kAccentDim, theme::kBackground);
    c.fillSmoothCircle(cx, cy, 24, theme::kError, theme::kAccentDim);
    gfx.icon(Icon::kMic, cx, cy, 26, theme::kText, theme::kError);
    char timer[24];
    const uint32_t seconds = mic_->elapsedMs() / 1000;
    snprintf(timer, sizeof(timer), "%02lu:%02lu / 00:30", static_cast<unsigned long>(seconds / 60),
             static_cast<unsigned long>(seconds % 60));
    gfx.text(timer, cx, 112, Font::kBody, theme::kText, TC_DATUM);
    gfx.progress(60, 134, theme::kWidth - 120, 4,
                 mic_->elapsedMs() / (Microphone::kMaxSeconds * 1000.0f), theme::kError,
                 theme::kSurfaceHigh);
    gfx.text("clique: parar e transcrever · botão: cancelar", cx, 148, Font::kSmall,
             theme::kTextFaint, TC_DATUM);
  } else if (stage_ == Stage::kTranscribing) {
    gfx.spinner(cx, cy, 22, theme::kInfo, theme::kBackground);
    gfx.text("Transcrevendo com o Gemini…", cx, 112, Font::kBody, theme::kText, TC_DATUM);
    gfx.text("botão: cancelar", cx, 148, Font::kSmall, theme::kTextFaint, TC_DATUM);
  } else {
    gfx.icon(Icon::kCross, cx, cy - 6, 30, theme::kError, theme::kBackground);
    char line[96];
    size_t used = 0;
    int16_t y = 98;
    const char* text = message_.c_str();
    for (uint8_t row = 0; row < 3 && text[used] != '\0'; ++row) {
      const size_t step = gfx.wrapLine(text + used, Font::kBody, theme::kWidth - 30, line, sizeof(line));
      if (step == 0) break;
      gfx.text(line, cx, y, Font::kBody, theme::kText, TC_DATUM);
      used += step;
      y += 18;
    }
    gfx.text("clique: gravar de novo · botão: sair", cx, 152, Font::kSmall, theme::kTextFaint, TC_DATUM);
  }
}
