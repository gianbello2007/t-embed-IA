#include "hardware/Microphone.h"

#include <driver/i2s.h>

#include "BoardPins.h"
#include "core/Psram.h"

namespace {
constexpr i2s_port_t kPort = I2S_NUM_0;  // PDM RX is only available on I2S0

void put16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}

void put32(uint8_t* p, uint32_t v) {
  for (uint8_t i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
}  // namespace

bool Microphone::install() {
  i2s_config_t config = {};
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_PDM);
  config.sample_rate = kSampleRate;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  config.dma_buf_count = 8;
  config.dma_buf_len = 512;
  config.use_apll = false;
  if (i2s_driver_install(kPort, &config, 0, nullptr) != ESP_OK) {
    error_ = "falha ao iniciar o I2S";
    return false;
  }
  installed_ = true;

  i2s_pin_config_t pinConfig = {};
  pinConfig.mck_io_num = I2S_PIN_NO_CHANGE;
  pinConfig.bck_io_num = I2S_PIN_NO_CHANGE;
  pinConfig.ws_io_num = pins::kMicClock;
  pinConfig.data_out_num = I2S_PIN_NO_CHANGE;
  pinConfig.data_in_num = pins::kMicData;
  if (i2s_set_pin(kPort, &pinConfig) != ESP_OK) {
    error_ = "falha ao configurar os pinos do microfone";
    i2s_driver_uninstall(kPort);
    installed_ = false;
    return false;
  }
  i2s_zero_dma_buffer(kPort);
  return true;
}

void Microphone::uninstall() {
  if (!installed_) return;
  i2s_driver_uninstall(kPort);
  installed_ = false;
}

bool Microphone::start() {
  if (recording_) return true;
  stopStream();
  error_ = "";
  capacity_ = kSampleRate * kMaxSeconds;
  if (buffer_ == nullptr) {
    buffer_ = static_cast<uint8_t*>(psramAlloc(kHeaderBytes + capacity_ * 2));
  }
  if (buffer_ == nullptr) {
    error_ = "sem memória para gravar";
    return false;
  }
  if (!install()) return false;
  samples_ = 0;
  level_ = 0;
  dc_ = 0;
  meter_.reset();
  startedAt_ = millis();
  recording_ = true;
  return true;
}

bool Microphone::startStream() {
  if (streaming_) return true;
  if (recording_) stop();
  error_ = "";
  if (!install()) return false;
  level_ = 0;
  dc_ = 0;
  gain_.reset();
  settle_ = kSampleRate / 10;
  streaming_ = true;
  return true;
}

size_t Microphone::readStream(int16_t* out, size_t count) {
  if (!streaming_) return 0;
  size_t total = 0;
  while (total < count) {
    size_t bytesRead = 0;
    if (i2s_read(kPort, out + total, min<size_t>(count - total, 512) * 2, &bytesRead, 0) != ESP_OK || bytesRead == 0) break;
    total += bytesRead / 2;
  }
  if (total == 0) return 0;
  const int32_t peak = clean(out, total);
  if (settle_ > 0) {
    settle_ -= min(settle_, total);
    return 0;
  }
  follow(peak);
  gain_.process(out, total);
  return total;
}

void Microphone::stopStream() {
  if (!streaming_) return;
  streaming_ = false;
  level_ = 0;
  uninstall();
}

int32_t Microphone::clean(int16_t* samples, size_t count) {
  int32_t peak = 0;
  for (size_t i = 0; i < count; ++i) {
    int32_t s = samples[i];
    dc_ += (s - dc_) / 64;  // slow DC tracker
    s -= dc_;
    samples[i] = static_cast<int16_t>(constrain(s, -32768, 32767));
    peak = max<int32_t>(peak, abs(s));
  }
  return peak;
}

void Microphone::follow(int32_t peak) {
  const float instant = min(1.0f, peak / 8000.0f);
  level_ = instant > level_ ? instant : level_ * 0.85f + instant * 0.15f;
}

bool Microphone::full() const {
  return samples_ >= capacity_;
}

uint32_t Microphone::elapsedMs() const {
  return recording_ ? millis() - startedAt_ : durationMs();
}

void Microphone::poll() {
  if (!recording_) return;
  int16_t* pcm = reinterpret_cast<int16_t*>(buffer_ + kHeaderBytes);
  int32_t peak = 0;
  while (samples_ < capacity_) {
    size_t bytesRead = 0;
    const size_t room = min<size_t>(capacity_ - samples_, 512) * 2;
    if (i2s_read(kPort, pcm + samples_, room, &bytesRead, 0) != ESP_OK || bytesRead == 0) break;
    const size_t count = bytesRead / 2;
    peak = max<int32_t>(peak, clean(pcm + samples_, count));
    meter_.add(pcm + samples_, count);
    samples_ += count;
  }
  follow(peak);
  if (full()) stop();
}

void Microphone::stop() {
  if (!recording_) return;
  poll();
  recording_ = false;
  uninstall();
  // Normalize to ~90% of full scale so quiet speech still transcribes well.
  int16_t* pcm = reinterpret_cast<int16_t*>(buffer_ + kHeaderBytes);
  int32_t peak = 1;
  for (size_t i = 0; i < samples_; ++i) peak = max<int32_t>(peak, abs(static_cast<int32_t>(pcm[i])));
  const int32_t gain = min<int32_t>(16 * 256, 29491 * 256 / peak);  // 8.8 fixed point, at most 16x
  if (gain > 256) {
    for (size_t i = 0; i < samples_; ++i) {
      pcm[i] = static_cast<int16_t>(constrain((pcm[i] * gain) >> 8, -32768, 32767));
    }
  }
  writeHeader();
}

void Microphone::release() {
  if (recording_) stop();
  if (buffer_ != nullptr) heap_caps_free(buffer_);
  buffer_ = nullptr;
  samples_ = 0;
}

uint8_t* Microphone::detach(size_t& bytes) {
  if (recording_) stop();
  bytes = wavBytes();
  uint8_t* wav = buffer_;
  buffer_ = nullptr;
  samples_ = 0;
  return wav;
}

void Microphone::writeHeader() {
  const uint32_t dataBytes = samples_ * 2;
  uint8_t* h = buffer_;
  memcpy(h, "RIFF", 4);
  put32(h + 4, 36 + dataBytes);
  memcpy(h + 8, "WAVEfmt ", 8);
  put32(h + 16, 16);           // PCM chunk size
  put16(h + 20, 1);            // PCM
  put16(h + 22, 1);            // mono
  put32(h + 24, kSampleRate);
  put32(h + 28, kSampleRate * 2);
  put16(h + 32, 2);            // block align
  put16(h + 34, 16);           // bits per sample
  memcpy(h + 36, "data", 4);
  put32(h + 40, dataBytes);
}
