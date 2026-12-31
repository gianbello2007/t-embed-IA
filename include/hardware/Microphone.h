#pragma once

#include <Arduino.h>

#include "lab/AudioTools.h"
#include "voice/Codec.h"

// PDM microphone (SPM1423, data GPIO42, clock GPIO39) on I2S0 in PDM RX mode,
// 16 kHz, 16-bit mono.  Records into a PSRAM buffer that already starts with
// a 44-byte WAV header, so the result can be sent as audio/wav as is.
// The driver is installed only while recording.
//
// startStream() listens without a limit instead: the sound is handed over by
// readStream() as it comes and nothing is kept.
class Microphone {
 public:
  static constexpr uint32_t kSampleRate = 16000;
  static constexpr uint32_t kMaxSeconds = 30;
  static constexpr size_t kHeaderBytes = 44;

  bool start();          // false (see error()) if the driver or buffer fails
  void poll();           // drain DMA buffers; call every frame while recording
  void stop();           // finalize the WAV (normalized) and free the driver
  void release();        // free the recording buffer
  // Hands the finished WAV over to the caller, who frees it with
  // heap_caps_free (after stop(); nullptr when there is no recording).
  uint8_t* detach(size_t& bytes);

  bool startStream();
  // Sound since the last call, levelled for speech; call every frame (the
  // driver holds a quarter of a second).
  size_t readStream(int16_t* out, size_t count);
  void stopStream();
  bool streaming() const { return streaming_; }

  bool recording() const { return recording_; }
  bool full() const;
  uint32_t elapsedMs() const;
  float level() const { return level_; }  // 0..1, smoothed
  const uint8_t* wav() const { return buffer_; }
  size_t wavBytes() const { return buffer_ != nullptr ? kHeaderBytes + samples_ * 2 : 0; }
  uint32_t durationMs() const { return samples_ * 1000 / kSampleRate; }
  const char* error() const { return error_; }
  // Levels of the recording as captured (before the normalization in stop()),
  // and the DC offset the tracker removed.  For the Hardware Lab.
  const audio::LevelMeter& meter() const { return meter_; }
  int32_t dcOffset() const { return dc_; }
  const int16_t* samples() const {
    return buffer_ != nullptr ? reinterpret_cast<const int16_t*>(buffer_ + kHeaderBytes) : nullptr;
  }
  size_t sampleCount() const { return samples_; }

 private:
  bool install();
  void uninstall();
  // Removes the DC offset in place and returns the peak.
  int32_t clean(int16_t* samples, size_t count);
  void follow(int32_t peak);
  void writeHeader();

  uint8_t* buffer_{nullptr};
  size_t capacity_{0};  // samples
  size_t samples_{0};
  bool recording_{false};
  bool streaming_{false};
  size_t settle_{0};  // samples to throw away: the click of the microphone waking up
  voice::StreamGain gain_;
  bool installed_{false};
  uint32_t startedAt_{0};
  float level_{0};
  int32_t dc_{0};
  const char* error_{""};
  audio::LevelMeter meter_{kSampleRate};
};
