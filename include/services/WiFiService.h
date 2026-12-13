#pragma once

#include <Arduino.h>

// Wi-Fi station manager.
//
// Known networks live in NVS (namespace "tembed-wifi"), never on the MicroSD
// and never in the Arduino/IDF driver's own persistent store.  Every method is
// non-blocking: tick() advances a small state machine from the main loop.
// Passwords are never printed, returned to the UI or logged.
class WiFiService {
 public:
  static constexpr uint8_t kMaxKnown = 5;
  static constexpr uint8_t kMaxScanResults = 12;
  static constexpr size_t kSsidMax = 32;
  static constexpr size_t kPasswordMax = 64;

  enum class State : uint8_t {
    kOff,          // no known networks, radio off
    kIdle,         // radio on, waiting before the next attempt
    kScanning,     // asynchronous scan in progress
    kConnecting,   // WiFi.begin() issued, waiting for an IP
    kConnected,
    kDisabled,     // user asked to stay offline
  };

  struct ScanResult {
    char ssid[kSsidMax + 1];
    int32_t rssi;
    bool secure;
    bool known;
  };

  enum class AddResult : uint8_t { kAdded, kUpdated, kInvalid, kFull, kStorageError };

  // `autoConnect` false (safe mode): load the networks but leave the radio
  // off until the user connects.
  void begin(bool autoConnect = true);
  void tick();

  // Configuration (persisted in NVS).
  AddResult addNetwork(const char* ssid, const char* password);
  bool forgetNetwork(const char* ssid);
  uint8_t knownCount() const;
  const char* knownSsid(uint8_t index) const;
  bool configured() const;

  // Control.
  void requestScan();
  void connectNow();
  void disconnect();

  // Status for UI and console.
  State state() const;
  const char* stateLabel() const;
  bool connected() const;
  int32_t rssi() const;
  const char* currentSsid() const;
  String ipAddress() const;
  uint8_t scanCount() const;
  const ScanResult& scanResult(uint8_t index) const;
  uint32_t scanCompletedAt() const;

 private:
  struct Known {
    char ssid[kSsidMax + 1];
    char password[kPasswordMax + 1];
  };

  void load();
  bool save();
  int8_t findKnown(const char* ssid) const;
  void startScan();
  void collectScan(int16_t found);
  bool beginBestCandidate();
  void enterIdle(uint32_t delayMs);

  Known known_[kMaxKnown]{};
  uint8_t knownCount_{0};
  ScanResult scan_[kMaxScanResults]{};
  uint8_t scanCount_{0};
  uint32_t scanCompletedAt_{0};

  State state_{State::kOff};
  uint32_t stateSince_{0};
  uint32_t idleUntil_{0};
  uint32_t backoffMs_{0};
  bool userScanPending_{false};
  bool autoConnect_{true};  // false after disconnect() until connectNow()
  // Candidates for this connection round, as indexes into known_, strongest first.
  int8_t candidates_[kMaxKnown]{};
  uint8_t candidateCount_{0};
  uint8_t candidateNext_{0};
  char currentSsid_[kSsidMax + 1]{};
};
