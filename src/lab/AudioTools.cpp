#include "lab/AudioTools.h"

#include <cmath>

namespace audio {
namespace {

// One period of a sine, 256 steps, Q15.
int16_t sineAt(uint32_t phase) {
  static int16_t table[257];
  static bool ready = false;
  if (!ready) {
    for (int i = 0; i <= 256; ++i) {
      table[i] = static_cast<int16_t>(std::lround(32767.0 * std::sin(2.0 * 3.14159265358979323846 * i / 256.0)));
    }
    ready = true;
  }
  const uint32_t index = phase >> 24;
  const int32_t frac = static_cast<int32_t>((phase >> 8) & 0xFFFF);
  const int32_t a = table[index];
  const int32_t b = table[index + 1];
  return static_cast<int16_t>(a + (((b - a) * frac) >> 16));
}

// C major scale, C5..C6.
constexpr uint16_t kScale[] = {523, 587, 659, 698, 784, 880, 988, 1047};
constexpr uint8_t kScaleNotes = sizeof(kScale) / sizeof(kScale[0]);

}  // namespace

void ToneSynth::start(Program program, uint32_t sampleRate, uint32_t frequencyHz, uint32_t durationMs,
                      uint8_t volume) {
  program_ = program;
  rate_ = sampleRate == 0 ? 16000 : sampleRate;
  baseHz_ = frequencyHz == 0 ? 440 : frequencyHz;
  total_ = static_cast<uint32_t>(static_cast<uint64_t>(rate_) * durationMs / 1000);
  position_ = 0;
  phase_ = 0;
  setVolume(volume);
  frequency_ = frequencyAt(0);
}

void ToneSynth::setVolume(uint8_t volume) {
  if (volume > 100) volume = 100;
  gain_ = static_cast<int32_t>(32767L * volume * volume / 10000);
}

float ToneSynth::progress() const {
  return total_ == 0 ? 1.0f : static_cast<float>(position_) / static_cast<float>(total_);
}

uint32_t ToneSynth::frequencyAt(uint32_t sample) const {
  switch (program_) {
    case Program::kTone:
      return baseHz_;
    case Program::kSweep: {
      // Exponential sweep 100 Hz -> 8 kHz (or Nyquist minus a margin).
      const double top = std::fmin(8000.0, rate_ * 0.45);
      const double t = total_ == 0 ? 0.0 : static_cast<double>(sample) / total_;
      return static_cast<uint32_t>(100.0 * std::pow(top / 100.0, t));
    }
    case Program::kScale: {
      const uint32_t note = total_ == 0 ? 0 : static_cast<uint32_t>(static_cast<uint64_t>(sample) * kScaleNotes / total_);
      return kScale[note < kScaleNotes ? note : kScaleNotes - 1];
    }
  }
  return baseHz_;
}

size_t ToneSynth::render(int16_t* out, size_t count) {
  size_t n = 0;
  const uint32_t fade = rate_ / 100;  // 10 ms
  const uint32_t noteLength = program_ == Program::kScale ? total_ / kScaleNotes : total_;
  while (n < count && position_ < total_) {
    if ((position_ & 63) == 0) frequency_ = frequencyAt(position_);
    const uint32_t step = static_cast<uint32_t>((static_cast<uint64_t>(frequency_) << 32) / rate_);
    int32_t s = (static_cast<int32_t>(sineAt(phase_)) * gain_) >> 15;
    // Fade at the start and end of the program (and of each note of the scale).
    const uint32_t inNote = noteLength == 0 ? position_ : position_ % noteLength;
    const uint32_t toEnd = noteLength == 0 ? total_ - position_ : noteLength - inNote;
    uint32_t envelope = fade;
    if (inNote < fade) envelope = inNote;
    if (toEnd < envelope) envelope = toEnd;
    if (total_ - position_ < envelope) envelope = total_ - position_;
    if (envelope < fade) s = static_cast<int32_t>(static_cast<int64_t>(s) * envelope / fade);
    out[n++] = static_cast<int16_t>(s);
    phase_ += step;
    ++position_;
  }
  return n;
}

void LevelMeter::reset() {
  *this = LevelMeter(rate_);
}

void LevelMeter::add(const int16_t* samples, size_t count) {
  const uint32_t window = rate_ / 20;  // 50 ms
  for (size_t i = 0; i < count; ++i) {
    const int32_t s = samples[i];
    const int32_t a = s < 0 ? -s : s;
    if (a > peak_) peak_ = a;
    if (a >= 32700) ++clipped_;
    sum_ += s;
    const double sq = static_cast<double>(s) * s;
    sumSquares_ += sq;
    windowSquares_ += sq;
    if (++windowCount_ >= window) {
      const double rms = std::sqrt(windowSquares_ / windowCount_);
      if (quietest_ < 0 || rms < quietest_) quietest_ = rms;
      windowSquares_ = 0;
      windowCount_ = 0;
    }
  }
  count_ += static_cast<uint32_t>(count);
}

float LevelMeter::dc() const {
  return count_ == 0 ? 0.0f : static_cast<float>(static_cast<double>(sum_) / count_);
}

float LevelMeter::toDbfs(double amplitude) {
  if (amplitude < 1.0) return -96.0f;
  return static_cast<float>(20.0 * std::log10(amplitude / 32768.0));
}

float LevelMeter::rmsDbfs() const {
  if (count_ == 0) return -96.0f;
  return toDbfs(std::sqrt(sumSquares_ / count_));
}

float LevelMeter::peakDbfs() const {
  return toDbfs(peak_);
}

float LevelMeter::noiseFloorDbfs() const {
  return quietest_ < 0 ? rmsDbfs() : toDbfs(quietest_);
}

}  // namespace audio
