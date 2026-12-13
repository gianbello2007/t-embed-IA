#pragma once

#include <Arduino.h>

#include "lab/AudioTools.h"

// MAX98357A class-D amplifier on I2S1 (BCLK GPIO46, LRCLK GPIO40, DATA
// GPIO7), powered by the shared peripheral rail.  The driver is installed
// only while something plays and is fed from the UI task (tick()), a DMA
// block at a time, so nothing blocks.
//
// Sources: a test program (ToneSynth) or a 16-bit mono PCM buffer that the
// caller keeps alive while it plays (the microphone recording).
class Speaker {
 public:
  static constexpr uint32_t kSampleRate = 16000;

  bool playProgram(audio::Program program, uint32_t frequencyHz, uint32_t durationMs);
  bool playPcm(const int16_t* samples, size_t count);
  void stop();
  void tick();  // call every frame while playing

  bool playing() const { return state_ != State::kIdle; }
  float progress() const;
  uint32_t frequency() const;  // current test frequency (0 for PCM)
  void setVolume(uint8_t volume);  // 0..100
  uint8_t volume() const { return volume_; }
  const char* error() const { return error_; }

 private:
  enum class State : uint8_t { kIdle, kPlaying, kDraining };
  bool install();
  void uninstall();
  size_t fill(int16_t* mono, size_t count);
  bool flushPending();

  State state_{State::kIdle};
  bool installed_{false};
  bool usingSynth_{false};
  audio::ToneSynth synth_;
  const int16_t* pcm_{nullptr};
  size_t pcmCount_{0};
  size_t pcmPosition_{0};
  uint8_t volume_{60};
  uint32_t drainUntil_{0};
  int16_t pending_[256 * 2]{};  // one stereo block waiting for DMA room
  size_t pendingBytes_{0};
  size_t pendingOffset_{0};
  const char* error_{""};
};
