#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <memory>

#include "phone/BleLink.h"
#include "phone/Session.h"
#include "phone/WifiLink.h"

struct Services;

namespace phone {

// The T-Embed app of the phone: Bluetooth, the fast lane on the local
// network, and what connects both to the firmware (docs/PHONE_APP.md).
//
// Off until the user turns it on in the Celular app; then it stays on across
// restarts.  A task of its own ("celular", core 0) talks to the phone, reads
// and writes the card and compresses the screen; the main loop only copies a
// frame when one is wanted, types the text that arrived and publishes the
// status, so watching the screen costs the interface a few milliseconds a
// frame.  Kept in internal RAM (atomics); buffers live in PSRAM.
class PhoneService : public Board {
 public:
  enum class State : uint8_t { kOff, kWaiting, kPairing, kConnected };
  struct Moving {
    char name[64]{};
    bool toPhone{false};
    uint32_t done{0};
    uint32_t size{0};
    uint32_t bytesPerSecond{0};
  };

  // `mayStart` false (safe mode): stays off until the user turns it on.
  void begin(Services& services, bool mayStart);
  void tick();  // main loop, after the interface

  bool turnOn(const char*& why);
  void turnOff();
  void allowPairing(bool allow) { ble_.allowPairing(allow); }
  void forgetPhones();

  State state() const;
  uint32_t code() const { return ble_.code(); }
  uint8_t phones() const { return ble_.phones(); }
  void phoneName(char* out, size_t size) const;
  bool onWifi() const { return fast_; }
  // Someone is looking at the screen on the phone: it must not turn off.
  bool watched() const { return watched_; }
  // False when nothing is being sent.
  bool moving(Moving& out) const;

  // Board (phone task).
  void greeted(const char* phoneName) override;
  void status(Status& out) override;
  void press(InputEventType type) override;
  bool type(const char* text, size_t length, bool done) override;
  void setClock(uint32_t unixTime) override;
  bool offerWifi(WifiOffer& offer, const char*& why) override;
  bool watch(bool on) override;
  const uint16_t* takeFrame() override;
  void frameDone() override;
  const char* inUse(const char* path) override;
  void filesChanged() override { filesChanged_ = true; }
  void moving(const char* name, bool toPhone, uint32_t done, uint32_t size) override;

  // One round of the phone task; true when there is more to do.
  bool serve();

 private:
  static constexpr size_t kTextRoom = 1024;
  static constexpr uint32_t kWifiSilenceMs = 20000;

  static void taskMain(void* self);
  void endSessions();
  void publish();

  Services* services_{nullptr};
  BleLink ble_;
  WifiLink wifi_;
  TaskHandle_t task_{nullptr};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> stopped_{true};

  // Phone task.
  std::unique_ptr<Session> bleSession_;
  std::unique_ptr<Session> wifiSession_;
  uint32_t bleConnection_{0};
  bool servingWifi_{false};
  Upload upload_;

  std::atomic<bool> connected_{false};
  std::atomic<bool> fast_{false};
  std::atomic<bool> filesChanged_{false};

  // Screen: the main loop fills frame_ when it is wanted.
  std::atomic<uint8_t> watchers_{0};
  std::atomic<bool> watched_{false};
  std::atomic<bool> frameWanted_{false};
  std::atomic<bool> frameReady_{false};
  std::atomic<bool> frameFirst_{false};
  uint16_t* frame_{nullptr};
  uint32_t frameSeen_{0};

  // Shared, inside the critical section.
  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  Status status_{};
  char phoneName_[48]{};
  char editing_[kMaxPath + 1]{};
  char text_[kTextRoom]{};
  size_t textUsed_{0};
  bool textDone_{false};
  Moving moving_{};
  uint32_t movingFrom_{0};
  uint32_t movingSince_{0};
  uint32_t movingAt_{0};

  // Main loop.
  uint32_t publishedAt_{0};
  bool wasConnected_{false};
};

}  // namespace phone
