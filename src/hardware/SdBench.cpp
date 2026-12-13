#include "hardware/SdBench.h"

#include <SD.h>

#include "core/Psram.h"
#include "hardware/SpiBus.h"
#include "hardware/Storage.h"
#include "lab/SdPattern.h"

void SdBench::begin(Storage& storage, SpiBus& bus) {
  storage_ = &storage;
  bus_ = &bus;
}

bool SdBench::start() {
  if (active()) return false;
  error_ = "";
  writeKBps_ = readKBps_ = 0;
  if (storage_ == nullptr || !storage_->isMounted()) {
    finish(Phase::kFailed, "MicroSD não montado");
    return false;
  }
  bus_->lock();
  const uint64_t freeBytes = storage_->totalBytes() - storage_->usedBytes();
  bus_->unlock();
  if (freeBytes < kTotalBytes * 2) {
    finish(Phase::kFailed, "pouco espaço livre no cartão");
    return false;
  }
  if (buffer_ == nullptr) buffer_ = static_cast<uint8_t*>(psramAlloc(kBlock));
  if (buffer_ == nullptr) {
    finish(Phase::kFailed, "sem memória para o teste");
    return false;
  }
  bus_->lock();
  SD.remove(kPath);
  file_ = SD.open(kPath, FILE_WRITE);
  const bool ok = static_cast<bool>(file_);
  bus_->unlock();
  if (!ok) {
    finish(Phase::kFailed, "não foi possível criar o arquivo de teste");
    return false;
  }
  seed_ = esp_random();
  offset_ = 0;
  busyMicros_ = 0;
  phase_ = Phase::kWriting;
  return true;
}

void SdBench::step() {
  if (!active()) return;
  if (phase_ == Phase::kWriting) sdtest::fill(buffer_, kBlock, offset_, seed_);
  bus_->lock();
  const uint32_t t0 = micros();
  bool ok;
  if (phase_ == Phase::kWriting) {
    ok = file_.write(buffer_, kBlock) == kBlock;
    if (ok && offset_ + kBlock >= kTotalBytes) {
      file_.flush();
      file_.close();
    }
  } else {
    ok = file_.read(buffer_, kBlock) == kBlock;
  }
  busyMicros_ += micros() - t0;
  bus_->unlock();
  if (ok && phase_ == Phase::kReading) ok = sdtest::verify(buffer_, kBlock, offset_, seed_) < 0;
  if (!ok) {
    finish(Phase::kFailed, phase_ == Phase::kWriting ? "falha ao gravar no cartão"
                                                     : "os dados lidos não conferem com os gravados");
    return;
  }
  offset_ += kBlock;
  if (offset_ < kTotalBytes) return;
  if (phase_ == Phase::kWriting) {
    writeKBps_ = sdtest::kilobytesPerSecond(kTotalBytes, busyMicros_);
    bus_->lock();
    file_ = SD.open(kPath, FILE_READ);
    ok = static_cast<bool>(file_);
    bus_->unlock();
    if (!ok) {
      finish(Phase::kFailed, "não foi possível reabrir o arquivo de teste");
      return;
    }
    phase_ = Phase::kReading;
    offset_ = 0;
    busyMicros_ = 0;
  } else {
    readKBps_ = sdtest::kilobytesPerSecond(kTotalBytes, busyMicros_);
    finish(Phase::kDone, "");
  }
}

void SdBench::cancel() {
  if (active()) finish(Phase::kFailed, "cancelado");
}

float SdBench::progress() const {
  const float part = static_cast<float>(offset_) / kTotalBytes;
  if (phase_ == Phase::kWriting) return part * 0.5f;
  if (phase_ == Phase::kReading) return 0.5f + part * 0.5f;
  return phase_ == Phase::kDone ? 1.0f : 0.0f;
}

void SdBench::finish(Phase phase, const char* error) {
  phase_ = phase;
  error_ = error;
  if (bus_ != nullptr && storage_ != nullptr && storage_->isMounted()) {
    bus_->lock();
    if (file_) file_.close();
    SD.remove(kPath);
    bus_->unlock();
  }
  if (buffer_ != nullptr) {
    heap_caps_free(buffer_);
    buffer_ = nullptr;
  }
}
