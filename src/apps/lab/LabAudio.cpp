#include "apps/HardwareLabApp.h"

#include "core/AppManager.h"
#include "hardware/Microphone.h"
#include "hardware/Speaker.h"
#include "services/FileOps.h"

namespace {
constexpr uint32_t kRecordMs = 5000;
enum MicAction { kAgain = 1, kListen, kSave };
}  // namespace

// ================================================================ microphone

void LabMicScreen::onEnter() {
  state_ = State::kIdle;
  peakHold_ = 0;
  for (float& h : history_) h = 0;
  historyIndex_ = 0;
  ownsRecording_ = false;
}

void LabMicScreen::onExit() {
  services_->speaker->stop();
  // The recording stays for the speaker test; the Lab frees it on exit.
  if (ownsRecording_ && services_->mic->recording()) services_->mic->stop();
  ownsRecording_ = false;
  sheet_.close();
}

void LabMicScreen::startRecording() {
  services_->speaker->stop();
  if (!services_->mic->start()) {
    services_->apps->toast(services_->mic->error(), theme::kError);
    return;
  }
  ownsRecording_ = true;
  state_ = State::kRecording;
  peakHold_ = 0;
  for (float& h : history_) h = 0;
  historyIndex_ = 0;
  lastSample_ = millis();
}

void LabMicScreen::finishRecording() {
  Microphone& mic = *services_->mic;
  mic.stop();
  const audio::LevelMeter& m = mic.meter();
  peakDbfs_ = m.peakDbfs();
  rmsDbfs_ = m.rmsDbfs();
  floorDbfs_ = m.noiseFloorDbfs();
  clipped_ = m.clipped();
  dc_ = mic.dcOffset();
  durationMs_ = mic.durationMs();
  state_ = State::kResult;
}

void LabMicScreen::openActions() {
  sheet_.open("Gravação");
  sheet_.add(kAgain, Icon::kMic, "Gravar de novo");
  sheet_.add(kListen, Icon::kPlay, "Ouvir no alto-falante", "normalizado");
  if (services_->files->available()) sheet_.add(kSave, Icon::kSd, "Salvar WAV no MicroSD", "FILES");
}

void LabMicScreen::saveWav() {
  Microphone& mic = *services_->mic;
  FileOps& files = *services_->files;
  const PString path = files.uniqueName("/T-EMBED-AI/FILES", "lab-microfone.wav");
  if (files.writeText(path.c_str(), reinterpret_cast<const char*>(mic.wav()), mic.wavBytes())) {
    char text[64];
    snprintf(text, sizeof(text), "Salvo: %s", strrchr(path.c_str(), '/') + 1);
    services_->apps->toast(text, theme::kGood);
  } else {
    services_->apps->toast("Não foi possível salvar", theme::kError);
  }
}

bool LabMicScreen::handle(const InputEvent& event) {
  const int chosen = sheet_.handle(event);
  if (chosen != Sheet::kIgnored) {
    if (chosen == kAgain) {
      startRecording();
    } else if (chosen == kListen) {
      Microphone& mic = *services_->mic;
      if (services_->speaker->playPcm(mic.samples(), mic.sampleCount())) {
        state_ = State::kPlaying;
      } else {
        services_->apps->toast(services_->speaker->error(), theme::kError);
      }
    } else if (chosen == kSave) {
      saveWav();
    }
    return true;
  }
  if (event.type != InputEventType::kPrimaryClick) return false;
  switch (state_) {
    case State::kIdle:
      startRecording();
      break;
    case State::kRecording:
      finishRecording();
      break;
    case State::kResult:
      openActions();
      break;
    case State::kPlaying:
      services_->speaker->stop();
      state_ = State::kResult;
      break;
  }
  return true;
}

void LabMicScreen::tick() {
  if (state_ == State::kRecording) {
    Microphone& mic = *services_->mic;
    mic.poll();
    const float level = mic.level();
    peakHold_ = max(level, peakHold_ * 0.995f);
    if (millis() - lastSample_ >= 80) {
      lastSample_ = millis();
      history_[historyIndex_] = level;
      historyIndex_ = static_cast<uint8_t>((historyIndex_ + 1) % 64);
    }
    if (!mic.recording() || mic.elapsedMs() >= kRecordMs) finishRecording();
  } else if (state_ == State::kPlaying) {
    services_->speaker->tick();
    if (!services_->speaker->playing()) state_ = State::kResult;
  }
}

bool LabMicScreen::animating() const {
  return state_ == State::kRecording || state_ == State::kPlaying || sheet_.animating();
}

void LabMicScreen::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  char text[64];
  const char* subtitle = state_ == State::kRecording ? "gravando…" : "SPM1423 · PDM · 16 kHz";
  labui::header(gfx, Icon::kMic, "Microfone", subtitle, state_ == State::kRecording ? theme::kError : theme::kAccent);
  const int16_t top = theme::kContentTop + 46;

  if (state_ == State::kIdle) {
    gfx.text("Apertar para gravar 5 segundos", theme::kWidth / 2, top + 24, Font::kBody, theme::kText, TC_DATUM);
    gfx.text("fale a uns 20 cm, depois faça silêncio", theme::kWidth / 2, top + 48, Font::kSmall,
             theme::kTextMuted, TC_DATUM);
    labui::hint(gfx, "o resultado mostra pico, volume médio, ruído e cortes");
  } else if (state_ == State::kRecording) {
    Microphone& mic = *services_->mic;
    labui::meter(gfx, 14, top + 4, theme::kWidth - 28, 12, mic.level(), peakHold_, theme::kGood);
    // Level history.
    const int16_t gy = top + 26, gh = 50;
    for (uint8_t i = 0; i < 64; ++i) {
      const float v = history_[(historyIndex_ + i) % 64];
      const int16_t bh = static_cast<int16_t>(gh * constrain(v, 0.0f, 1.0f));
      if (bh > 0) c.fillRect(14 + i * 4 + 6, gy + gh - bh, 3, bh, theme::kAccent);
    }
    snprintf(text, sizeof(text), "%.1f s de %.0f", mic.elapsedMs() / 1000.0f, kRecordMs / 1000.0f);
    gfx.text(text, theme::kWidth / 2, gy + gh + 6, Font::kSmall, theme::kText, TC_DATUM);
    labui::hint(gfx, "apertar: parar agora");
  } else {
    int16_t y = top;
    snprintf(text, sizeof(text), "%.1f s", durationMs_ / 1000.0f);
    labui::row(gfx, y, "Duração", text);
    y += 15;
    snprintf(text, sizeof(text), "%.1f dBFS", peakDbfs_);
    labui::row(gfx, y, "Pico", text, peakDbfs_ > -1.0f ? theme::kWarning : 0);
    y += 15;
    snprintf(text, sizeof(text), "%.1f dBFS", rmsDbfs_);
    labui::row(gfx, y, "Volume médio (RMS)", text);
    y += 15;
    snprintf(text, sizeof(text), "%.1f dBFS", floorDbfs_);
    labui::row(gfx, y, "Ruído de fundo", text);
    y += 15;
    snprintf(text, sizeof(text), "%ld · cortes %lu", static_cast<long>(dc_), static_cast<unsigned long>(clipped_));
    labui::row(gfx, y, "Offset DC", text, clipped_ > 0 ? theme::kWarning : 0);
    y += 17;
    const char* verdict;
    uint16_t color = theme::kGood;
    if (peakDbfs_ < -70.0f) {
      verdict = "Sem sinal: o microfone não está entregando áudio";
      color = theme::kError;
    } else if (clipped_ > 20) {
      verdict = "Saturou: fale mais longe";
      color = theme::kWarning;
    } else if (peakDbfs_ < -35.0f) {
      verdict = "Sinal fraco: fale mais perto";
      color = theme::kWarning;
    } else {
      verdict = "Captura boa";
    }
    gfx.textFit(verdict, theme::kWidth / 2, y, theme::kWidth - 20, Font::kBold, color, TC_DATUM);
    if (state_ == State::kPlaying) {
      gfx.progress(14, theme::kHeight - 26, theme::kWidth - 28, 6, services_->speaker->progress(), theme::kAccent,
                   theme::kSurfaceHigh);
      labui::hint(gfx, "tocando · apertar: parar");
    } else {
      labui::hint(gfx, "apertar: gravar de novo, ouvir ou salvar");
    }
  }
  sheet_.draw(gfx);
}

// ================================================================ speaker

namespace {
enum SpeakerRow : uint8_t { kTone440, kTone1k, kSweep, kScale, kLastRecording, kVolume, kSpeakerRows };
}  // namespace

void LabSpeakerScreen::onEnter() {
  list_.reset(kSpeakerRows);
  editingVolume_ = false;
  playing_ = -1;
}

void LabSpeakerScreen::onExit() {
  services_->speaker->stop();
  playing_ = -1;
}

void LabSpeakerScreen::activate(uint16_t row) {
  Speaker& speaker = *services_->speaker;
  if (playing_ == static_cast<int>(row)) {
    speaker.stop();
    playing_ = -1;
    return;
  }
  bool ok = false;
  switch (row) {
    case kTone440:
      ok = speaker.playProgram(audio::Program::kTone, 440, 2000);
      break;
    case kTone1k:
      ok = speaker.playProgram(audio::Program::kTone, 1000, 2000);
      break;
    case kSweep:
      ok = speaker.playProgram(audio::Program::kSweep, 0, 4000);
      break;
    case kScale:
      ok = speaker.playProgram(audio::Program::kScale, 0, 3200);
      break;
    case kLastRecording: {
      Microphone& mic = *services_->mic;
      if (mic.sampleCount() == 0 || mic.recording()) {
        services_->apps->toast("Grave algo no teste do microfone antes", theme::kWarning);
        return;
      }
      ok = speaker.playPcm(mic.samples(), mic.sampleCount());
      break;
    }
    case kVolume:
      editingVolume_ = !editingVolume_;
      return;
  }
  if (ok) {
    playing_ = row;
  } else {
    services_->apps->toast(speaker.error(), theme::kError);
  }
}

bool LabSpeakerScreen::handle(const InputEvent& event) {
  if (editingVolume_) {
    Speaker& speaker = *services_->speaker;
    if (event.type == InputEventType::kRotateClockwise || event.type == InputEventType::kRotateCounterClockwise) {
      const int step = event.type == InputEventType::kRotateClockwise ? 5 : -5;
      speaker.setVolume(static_cast<uint8_t>(constrain(static_cast<int>(speaker.volume()) + step, 0, 100)));
      return true;
    }
    if (event.type == InputEventType::kPrimaryClick || event.type == InputEventType::kBackClick) {
      editingVolume_ = false;
      return true;
    }
  }
  if (list_.handle(event)) return true;
  if (event.type != InputEventType::kPrimaryClick) return false;
  activate(list_.selected());
  return true;
}

void LabSpeakerScreen::tick() {
  Speaker& speaker = *services_->speaker;
  speaker.tick();
  if (playing_ >= 0 && !speaker.playing()) playing_ = -1;
}

bool LabSpeakerScreen::animating() const {
  return playing_ >= 0 || list_.animating();
}

void LabSpeakerScreen::draw(Gfx& gfx) {
  Speaker& speaker = *services_->speaker;
  char sub[64];
  if (playing_ >= 0 && speaker.frequency() > 0) {
    snprintf(sub, sizeof(sub), "tocando · %lu Hz", static_cast<unsigned long>(speaker.frequency()));
  } else if (playing_ >= 0) {
    snprintf(sub, sizeof(sub), "tocando a gravação");
  } else {
    snprintf(sub, sizeof(sub), "MAX98357A · I2S · 16 kHz");
  }
  labui::header(gfx, Icon::kPlay, "Alto-falante", sub, playing_ >= 0 ? theme::kGood : theme::kAccent);
  if (playing_ >= 0) {
    gfx.progress(42, theme::kContentTop + 36, theme::kWidth - 58, 3, speaker.progress(), theme::kGood,
                 theme::kSurfaceHigh);
  }
  const int16_t top = theme::kContentTop + 44;
  list_.draw(gfx, top, theme::kContentHeight - 44 - 18, [&](uint16_t i, char* s, size_t n) {
    ListRow r;
    r.hasIcon = true;
    r.icon = Icon::kPlay;
    s[0] = '\0';
    switch (i) {
      case kTone440:
        r.title = "Tom 440 Hz (lá)";
        snprintf(s, n, "2 s");
        break;
      case kTone1k:
        r.title = "Tom 1 kHz";
        snprintf(s, n, "2 s");
        break;
      case kSweep:
        r.title = "Varredura 100 Hz–7 kHz";
        snprintf(s, n, "4 s");
        break;
      case kScale:
        r.title = "Escala de dó maior";
        snprintf(s, n, "8 notas");
        break;
      case kLastRecording:
        r.title = "Última gravação do microfone";
        r.icon = Icon::kMic;
        if (services_->mic->sampleCount() > 0) snprintf(s, n, "%.1f s", services_->mic->durationMs() / 1000.0f);
        break;
      case kVolume:
        r.title = editingVolume_ ? "Volume (girar para ajustar)" : "Volume";
        r.icon = Icon::kSettings;
        snprintf(s, n, "%u%%", speaker.volume());
        if (editingVolume_) r.detailColor = theme::kAccent;
        break;
    }
    if (static_cast<int>(i) == playing_) {
      r.titleColor = theme::kGood;
      r.icon = Icon::kCross;
    }
    r.detail = s[0] != '\0' ? s : nullptr;
    return r;
  });
  labui::hint(gfx, playing_ >= 0 ? "apertar de novo: parar" : "apertar: tocar · comece com volume baixo");
}
