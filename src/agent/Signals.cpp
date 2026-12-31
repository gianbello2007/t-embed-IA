#include "agent/Signals.h"

#include "hardware/Microphone.h"
#include "hardware/Rgb.h"
#include "hardware/Speaker.h"
#include "script/ScriptRunner.h"

namespace agent {

bool Signals::ledsTaken() const { return services_->scripts->running(); }

bool Signals::showLeds(const LedShow& show, uint32_t ms) {
  if (ledsTaken()) return false;
  show_ = show;
  litAt_ = millis();
  litMs_ = ms;
  lastFrame_ = 0;
  if (!lit_) services_->rgb->beginScript();
  lit_ = true;
  return true;
}

void Signals::stopLeds() {
  if (!lit_) return;
  lit_ = false;
  if (!ledsTaken()) services_->rgb->endScript();  // otherwise the script gives them back
}

bool Signals::play(const PVector<Note>& notes, uint8_t volume, const char*& why) {
  Speaker& speaker = *services_->speaker;
  why = "";
  if (services_->mic->recording() || services_->mic->streaming()) {
    why = "o microfone está em uso";
    return false;
  }
  if (speaker.playing() && !sounding_) {
    why = "o alto-falante está em uso";
    return false;
  }
  stopSound();
  renderMelody(notes, Speaker::kSampleRate, sound_);
  speaker.setVolume(volume);
  if (!speaker.playPcm(sound_.data(), sound_.size())) {
    why = speaker.error();
    PVector<int16_t>().swap(sound_);
    return false;
  }
  sounding_ = true;
  return true;
}

bool Signals::playSignal(const char* name, uint8_t volume) {
  const char* melody = melodyFor(name);
  PVector<Note> notes;
  PString bad;
  const char* why = "";
  return melody != nullptr && parseMelody(melody, notes, bad) && play(notes, volume, why);
}

void Signals::stopSound() {
  if (!sounding_) return;
  services_->speaker->stop();
  sounding_ = false;
  PVector<int16_t>().swap(sound_);
}

void Signals::tick() {
  if (sounding_) {
    services_->speaker->tick();
    if (!services_->speaker->playing()) stopSound();
  }
  if (!lit_) return;
  const uint32_t elapsed = millis() - litAt_;
  if (elapsed >= litMs_ || ledsTaken()) {
    stopLeds();
    return;
  }
  if (lastFrame_ != 0 && millis() - lastFrame_ < 25) return;
  lastFrame_ = millis();
  uint8_t colors[LedShow::kCount][3];
  show_.frame(elapsed, colors);
  for (uint8_t i = 0; i < LedShow::kCount; ++i) {
    services_->rgb->setScriptPixel(i, colors[i][0], colors[i][1], colors[i][2]);
  }
}

}  // namespace agent
