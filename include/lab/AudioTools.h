#pragma once

#include <cstddef>
#include <cstdint>

// Test signals for the speaker and level measurements for the microphone.
// Pure logic (16-bit mono PCM), tested on the host.
namespace audio {

enum class Program : uint8_t { kTone, kSweep, kScale };

// Renders a test program a block at a time, with 10 ms fades so nothing
// clicks.  `volume` is 0..100 (perceptual: squared).
class ToneSynth {
 public:
  void start(Program program, uint32_t sampleRate, uint32_t frequencyHz, uint32_t durationMs,
             uint8_t volume);
  // Writes up to `count` samples; returns how many (0 when finished).
  size_t render(int16_t* out, size_t count);
  bool finished() const { return position_ >= total_; }
  float progress() const;
  void setVolume(uint8_t volume);
  uint32_t currentFrequency() const { return frequency_; }

 private:
  uint32_t frequencyAt(uint32_t sample) const;
  Program program_{Program::kTone};
  uint32_t rate_{16000};
  uint32_t baseHz_{440};
  uint32_t frequency_{440};
  uint32_t total_{0};
  uint32_t position_{0};
  uint32_t phase_{0};  // 32-bit phase accumulator
  int32_t gain_{0};    // Q15
};

// Peak, RMS, DC, clipping and noise floor over a stream of samples.
class LevelMeter {
 public:
  explicit LevelMeter(uint32_t sampleRate = 16000) : rate_(sampleRate) {}
  void reset();
  void add(const int16_t* samples, size_t count);
  uint32_t samples() const { return count_; }
  int32_t peak() const { return peak_; }
  uint32_t clipped() const { return clipped_; }
  float dc() const;
  float rmsDbfs() const;
  float peakDbfs() const;
  // Quietest 50 ms window, in dBFS (the room's noise floor).
  float noiseFloorDbfs() const;

  static float toDbfs(double amplitude);

 private:
  uint32_t rate_;
  uint32_t count_{0};
  int32_t peak_{0};
  uint32_t clipped_{0};
  int64_t sum_{0};
  double sumSquares_{0};
  // 50 ms windows for the noise floor.
  double windowSquares_{0};
  uint32_t windowCount_{0};
  double quietest_{-1};
};

}  // namespace audio
