#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>

#include "phone/Session.h"

namespace phone {

// Bluetooth LE side of the link: one GATT service with two characteristics,
// `toBoard` (write without response) and `toPhone` (notify), both only over
// an encrypted link made by typing the code the board shows (passkey, LE
// Secure Connections) and kept for the next times (bond).
//
// Every packet starts with a counter: a hole means the radio stack dropped
// something, and the connection is ended rather than trusted.  Kept in
// internal RAM: the Bluetooth task writes here.
class BleLink : public Pipe {
 public:
  static const char* const kService;
  static const char* const kToBoard;
  static const char* const kToPhone;
  static constexpr uint8_t kMaxPhones = 3;
  // Bluetooth takes about 60 KB of internal RAM; the AI's secure connection
  // needs about 45 more at once.
  static constexpr uint32_t kMemoryNeeded = 110 * 1024;

  // Slow (some 200 ms); from the main loop.  `task` is woken when something
  // arrives.
  bool start(TaskHandle_t task, const char*& why);
  void stop();
  bool running() const { return running_; }

  // New phones may pair only while this is on (the Celular screen is open).
  // Closing it ends a pairing half done.
  void allowPairing(bool allow) {
    pairing_ = allow;
    if (!allow && code_ != 0) close();
  }
  // The code to type on the phone, 0 when none is being asked for.
  uint32_t code() const { return code_; }
  // Why the last phone was turned away ("" when it was not); clears it.
  const char* takeRefusal();
  uint8_t phones() const;
  void forgetPhones();

  // A number for each connection that became usable; 0 while there is none.
  uint32_t connection() const { return ready_ ? connections_.load() : 0; }

  // Reading and writing are about this connection only.
  void serve(uint32_t connection);

  bool open() const override { return ready_ && serving_ == connections_; }
  size_t read(uint8_t* out, size_t size) override;
  bool write(const uint8_t* data, size_t size) override;
  void close() override;
  size_t chunk() const override;
  uint32_t window() const override { return kRing / 2; }

 private:
  friend class BleEvents;
  static constexpr size_t kRing = 32768;
  static constexpr size_t kPacketMax = 514;

  void received(const uint8_t* data, size_t size);
  void becomeReady();
  void lost();

  TaskHandle_t task_{nullptr};
  bool running_{false};
  std::atomic<bool> pairing_{false};
  std::atomic<uint32_t> code_{0};
  std::atomic<const char*> refusal_{nullptr};
  std::atomic<uint16_t> handle_{0xFFFF};
  std::atomic<bool> secure_{false};
  std::atomic<bool> listening_{false};  // the phone asked for notifications
  std::atomic<bool> ready_{false};
  std::atomic<uint32_t> connections_{0};
  std::atomic<uint16_t> packet_{20};  // bytes a notification carries

  // One writer (Bluetooth) and one reader (phone task).
  uint8_t* ring_{nullptr};
  std::atomic<uint32_t> head_{0};
  std::atomic<uint32_t> tail_{0};
  uint8_t expected_{0};   // Bluetooth task
  uint8_t sent_{0};       // phone task
  uint32_t serving_{0};   // phone task
};

}  // namespace phone
