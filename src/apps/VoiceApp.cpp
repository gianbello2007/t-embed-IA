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
  for (float& bar : wave_) bar = 0;
  if (mic_->start()) {
    stage_ = Stage::kRecording;
    services_->rgb->setActivity(true, theme::kLedListening);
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
  services_->rgb->setActivity(true, theme::kLedInfo);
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
    if (millis() - waveAt_ >= 60) {
      waveAt_ = millis();
      wave_[waveNext_] = mic_->level();
      waveNext_ = (waveNext_ + 1) % kWaveBars;
    }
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
  Canvas& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  const int16_t cx = theme::kWidth / 2;

  if (stage_ == Stage::kRecording) {
    mascot_.setMood(Mascot::Mood::kListening);
    mascot_.setLevel(mic_->level());
    mascot_.draw(gfx, cx, theme::kContentTop + 58, 4);
    // Waveform: the newest bar on the right.
    constexpr int16_t kStep = 4;
    const int16_t left = cx - kWaveBars * kStep / 2;
    const int16_t middle = theme::kContentTop + 84;
    for (uint8_t i = 0; i < kWaveBars; ++i) {
      const float level = wave_[(waveNext_ + i) % kWaveBars];
      const int16_t h = 2 + static_cast<int16_t>(30 * min(1.0f, level));
      const uint8_t age = static_cast<uint8_t>(60 + 195 * i / kWaveBars);
      c.fillSmoothRoundRect(left + i * kStep, middle - h / 2, 2, h, 1,
                            Canvas::alphaBlend(age, theme::kAccent, theme::kBackground));
    }
    char timer[24];
    const uint32_t seconds = mic_->elapsedMs() / 1000;
    snprintf(timer, sizeof(timer), "%lu:%02lu de 0:%02lu", static_cast<unsigned long>(seconds / 60),
             static_cast<unsigned long>(seconds % 60), static_cast<unsigned long>(Microphone::kMaxSeconds));
    gfx.text(timer, cx, theme::kContentTop + 107, Font::kSmall, theme::kTextMuted, TC_DATUM);
    gfx.hint("clique: pronto · botão: cancelar");
  } else if (stage_ == Stage::kTranscribing) {
    mascot_.setMood(Mascot::Mood::kThinking);
    mascot_.scene(gfx, "Transcrevendo…", "o Gemini está passando sua fala para texto");
    gfx.hint("botão: cancelar");
  } else {
    mascot_.setMood(Mascot::Mood::kError);
    mascot_.scene(gfx, "Não deu certo", message_.c_str());
    gfx.hint("clique: gravar de novo · botão: sair");
  }
}
