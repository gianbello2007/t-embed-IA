#include "hardware/Speaker.h"

#include <driver/i2s.h>

#include "BoardPins.h"

namespace {
constexpr i2s_port_t kPort = I2S_NUM_1;  // I2S0 is the PDM microphone
constexpr size_t kBlock = 256;           // mono samples per refill step
constexpr int kDmaBuffers = 6;
constexpr int kDmaLength = 256;
// Speech from the network shares the UI task with saves to the MicroSD: a
// longer queue (128 ms at 24 kHz) keeps the voice whole.
constexpr int kStreamDmaLength = 512;
}  // namespace

bool Speaker::install(uint32_t sampleRate) {
  if (installed_) return true;
  rate_ = sampleRate;
  i2s_config_t config = {};
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX);
  config.sample_rate = sampleRate;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  config.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  config.dma_buf_count = kDmaBuffers;
  config.dma_buf_len = stream_ != nullptr ? kStreamDmaLength : kDmaLength;
  config.use_apll = false;
  config.tx_desc_auto_clear = true;  // underrun plays silence, not the last block
  if (i2s_driver_install(kPort, &config, 0, nullptr) != ESP_OK) {
    error_ = "falha ao iniciar o I2S do alto-falante";
    return false;
  }
  i2s_pin_config_t pinConfig = {};
  pinConfig.mck_io_num = I2S_PIN_NO_CHANGE;
  pinConfig.bck_io_num = pins::kSpeakerBclk;
  pinConfig.ws_io_num = pins::kSpeakerLrclk;
  pinConfig.data_out_num = pins::kSpeakerData;
  pinConfig.data_in_num = I2S_PIN_NO_CHANGE;
  if (i2s_set_pin(kPort, &pinConfig) != ESP_OK) {
    i2s_driver_uninstall(kPort);
    error_ = "falha ao configurar os pinos do alto-falante";
    return false;
  }
  i2s_zero_dma_buffer(kPort);
  installed_ = true;
  return true;
}

void Speaker::uninstall() {
  if (!installed_) return;
  i2s_zero_dma_buffer(kPort);
  i2s_driver_uninstall(kPort);
  installed_ = false;
  // Leave the data line low so the amplifier hears silence.
  pinMode(pins::kSpeakerData, OUTPUT);
  digitalWrite(pins::kSpeakerData, LOW);
}

bool Speaker::playProgram(audio::Program program, uint32_t frequencyHz, uint32_t durationMs) {
  stop();
  error_ = "";
  if (!install(kSampleRate)) return false;
  synth_.start(program, kSampleRate, frequencyHz, durationMs, volume_);
  usingSynth_ = true;
  state_ = State::kPlaying;
  tick();
  return true;
}

bool Speaker::playPcm(const int16_t* samples, size_t count) {
  stop();
  error_ = "";
  if (samples == nullptr || count == 0) {
    error_ = "nada para tocar";
    return false;
  }
  if (!install(kSampleRate)) return false;
  pcm_ = samples;
  pcmCount_ = count;
  pcmPosition_ = 0;
  usingSynth_ = false;
  state_ = State::kPlaying;
  tick();
  return true;
}

bool Speaker::playStream(voice::PcmRing& ring, uint32_t sampleRate) {
  stop();
  error_ = "";
  stream_ = &ring;
  streamEnds_ = false;
  usingSynth_ = false;
  if (!install(sampleRate)) {
    stream_ = nullptr;
    return false;
  }
  state_ = State::kPlaying;
  tick();
  return true;
}

void Speaker::stop() {
  state_ = State::kIdle;
  pendingBytes_ = pendingOffset_ = 0;
  pcm_ = nullptr;
  pcmCount_ = 0;
  pcmPosition_ = 0;
  stream_ = nullptr;
  streamEnds_ = false;
  level_ = 0;
  uninstall();
}

void Speaker::setVolume(uint8_t volume) {
  volume_ = volume > 100 ? 100 : volume;
  synth_.setVolume(volume_);
}

float Speaker::progress() const {
  if (state_ == State::kIdle) return 0.0f;
  if (usingSynth_) return synth_.progress();
  return pcmCount_ == 0 ? 1.0f : static_cast<float>(pcmPosition_) / static_cast<float>(pcmCount_);
}

uint32_t Speaker::frequency() const {
  return playing() && usingSynth_ ? synth_.currentFrequency() : 0;
}

size_t Speaker::fill(int16_t* mono, size_t count) {
  if (usingSynth_) return synth_.render(mono, count);
  const int32_t gain = static_cast<int32_t>(32767L * volume_ * volume_ / 10000);  // Q15, perceptual
  if (stream_ != nullptr) {
    const size_t n = stream_->read(mono, min(count * 2, stream_->available() & ~static_cast<size_t>(1))) / 2;
    int32_t peak = 0;
    for (size_t i = 0; i < n; ++i) {
      peak = max<int32_t>(peak, abs(static_cast<int32_t>(mono[i])));
      mono[i] = static_cast<int16_t>((static_cast<int32_t>(mono[i]) * gain) >> 15);
    }
    level_ = level_ * 0.7f + 0.3f * min(1.0f, peak / 16000.0f);
    return n;
  }
  const size_t n = min(count, pcmCount_ - pcmPosition_);
  for (size_t i = 0; i < n; ++i) {
    mono[i] = static_cast<int16_t>((static_cast<int32_t>(pcm_[pcmPosition_ + i]) * gain) >> 15);
  }
  pcmPosition_ += n;
  return n;
}

bool Speaker::flushPending() {
  while (pendingOffset_ < pendingBytes_) {
    size_t written = 0;
    i2s_write(kPort, reinterpret_cast<const uint8_t*>(pending_) + pendingOffset_, pendingBytes_ - pendingOffset_,
              &written, 0);
    if (written == 0) return false;  // DMA full: try again next frame
    pendingOffset_ += written;
  }
  pendingBytes_ = pendingOffset_ = 0;
  return true;
}

void Speaker::tick() {
  if (state_ == State::kIdle) return;
  if (state_ == State::kDraining) {
    // Let the DMA play out what is queued, then free the driver.
    if (static_cast<int32_t>(millis() - drainUntil_) >= 0) stop();
    return;
  }
  // Refill while the DMA has room; writes never block.  A block that did not
  // fit stays in pending_ and goes first next time, so nothing is dropped.
  const int blocks = kDmaBuffers * (stream_ != nullptr ? kStreamDmaLength / kDmaLength : 1) + 1;
  for (int guard = 0; guard < blocks; ++guard) {
    if (!flushPending()) return;
    int16_t mono[kBlock];
    const size_t n = fill(mono, kBlock);
    if (n == 0) {
      if (stream_ != nullptr && !streamEnds_) return;  // the network is late: silence meanwhile
      state_ = State::kDraining;
      drainUntil_ = millis() + ((blocks - 1) * kDmaLength * 1000UL) / rate_ + 20;
      return;
    }
    for (size_t i = 0; i < n; ++i) pending_[2 * i] = pending_[2 * i + 1] = mono[i];
    pendingBytes_ = n * 4;
    pendingOffset_ = 0;
  }
}
