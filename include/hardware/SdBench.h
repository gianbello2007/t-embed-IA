#pragma once

#include <Arduino.h>
#include <FS.h>

class SpiBus;
class Storage;

// MicroSD read/write test for the Hardware Lab: writes a pseudo-random file
// in TEMP, reads it back and checks every byte, then deletes it.  Runs a
// block per step() from the UI task, taking the SPI lock for each block only,
// so the interface keeps drawing.
class SdBench {
 public:
  enum class Phase : uint8_t { kIdle, kWriting, kReading, kDone, kFailed };
  static constexpr uint32_t kTotalBytes = 512 * 1024;
  static constexpr size_t kBlock = 8 * 1024;
  static constexpr const char* kPath = "/T-EMBED-AI/TEMP/lab-sdtest.bin";

  void begin(Storage& storage, SpiBus& bus);
  bool start();
  void step();   // call every frame while active()
  void cancel();
  bool active() const { return phase_ == Phase::kWriting || phase_ == Phase::kReading; }
  Phase phase() const { return phase_; }
  float progress() const;
  uint32_t writeKBps() const { return writeKBps_; }
  uint32_t readKBps() const { return readKBps_; }
  const char* error() const { return error_; }

 private:
  void finish(Phase phase, const char* error);

  Storage* storage_{nullptr};
  SpiBus* bus_{nullptr};
  Phase phase_{Phase::kIdle};
  uint8_t* buffer_{nullptr};
  fs::File file_;
  uint32_t offset_{0};
  uint32_t seed_{0};
  uint64_t busyMicros_{0};
  uint32_t writeKBps_{0};
  uint32_t readKBps_{0};
  const char* error_{""};
};
