#pragma once

#include <Arduino.h>

#include "services/WiFiLogic.h"

// Wi-Fi station manager.
//
// Known networks live in NVS (namespace "tembed-wifi"), never on the MicroSD
// and never in the Arduino/IDF driver's own persistent store.  Every method is
// non-blocking: tick() advances a small state machine from the main loop.
// Passwords are never printed, returned to the UI or logged.
//
// Connecting: a scan picks the strongest access point of each saved network,
// and WiFi.begin() goes straight to it (BSSID and channel, as the Bruce
// firmware does); if a whole round fails, the next one lets the driver look
// for the network itself.  Saved networks the scan did not show (hidden, or
// a scan that failed) are tried by name after the visible ones.  An attempt is judged by the driver's disconnect
// events (wifi::Attempt), because WiFi.status() keeps showing the previous
// failure.  Every failure and drop is kept with its reason for the log, the
// settings page and the diagnostic report.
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
    uint8_t bssid[6];  // strongest access point of this network
    int32_t channel;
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
  // Radio power saving (modem sleep): off while the screen is on, so the
  // connection answers at once and does not miss the router's beacons; on
  // while the screen is off.
  void setLowPower(bool lowPower);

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
  // Connections lost since boot, and the reason of the last failure or drop
  // (wifi::reasonLabel; 0 when there was none).
  uint16_t dropCount() const;
  uint8_t lastReason() const;
  // A line for the system log (no network names, no passwords), oldest
  // first; false when there is none.
  bool takeLogLine(char* out, size_t capacity);

 private:
  struct Known {
    char ssid[kSsidMax + 1];
    char password[kPasswordMax + 1];
  };
  struct Candidate {
    int8_t known;  // index into known_
    uint8_t bssid[6];
    int32_t channel;
  };
  static constexpr uint8_t kLogLines = 4;
  static constexpr size_t kLogLineMax = 96;

  void load();
  bool save();
  int8_t findKnown(const char* ssid) const;
  void startScan();
  void collectScan(int16_t found);
  bool beginBestCandidate();
  void enterIdle(uint32_t delayMs);
  void roundFailed();
  void readDropEvents();
  void logLine(const char* format, ...) __attribute__((format(printf, 2, 3)));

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
  // Candidates for this connection round, strongest first.
  Candidate candidates_[kMaxKnown]{};
  uint8_t candidateCount_{0};
  uint8_t candidateNext_{0};
  uint8_t visibleCandidates_{0};  // the first ones, seen in the scan
  bool scanStartFailed_{false};
  uint8_t failedRounds_{0};  // in a row; odd rounds do not pin the access point
  char currentSsid_[kSsidMax + 1]{};

  wifi::Attempt attempt_;
  uint32_t dropSeqSeen_{0};
  uint16_t drops_{0};
  uint8_t lastReason_{0};
  bool lowPower_{false};

  char log_[kLogLines][kLogLineMax]{};
  uint8_t logHead_{0};
  uint8_t logCount_{0};
};
