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
// Connecting: a scan picks the strongest access point of each saved network
// (out of every network it heard, not only the ones listed on screen), and
// WiFi.begin() goes straight to it (BSSID and channel, as the Bruce firmware
// does); if a whole round fails, the next one lets the driver look for the
// network itself.  Saved networks the scan did not show (hidden, or a scan
// that failed) are tried by name after the visible ones.  Each attempt makes
// up to wifi::kMaxTries tries, because many routers turn down the first
// association; it is judged by the driver's events (wifi::Attempt), because
// WiFi.status() keeps showing the previous failure.  What the last scan and
// attempts showed is kept for the diagnostic page (diag(), advice()), the
// log and the diagnostic report.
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
    uint8_t auth;      // wifi::Auth
  };

  // What the last scan and connection attempts showed (Configurações ->
  // Wi-Fi -> Diagnóstico, "wifi diag").
  struct Diag {
    bool scanned{false};       // a scan ended since boot
    bool scanFinished{false};  // and delivered its results
    int16_t scanFound{0};
    uint32_t scanMs{0};
    bool savedSeen{false};     // a saved network was among them
    const char* savedSsid{""};  // the strongest one
    int32_t savedRssi{0};
    int32_t savedChannel{0};
    uint8_t savedAuth{0};
    uint16_t failedAttempts{0};  // since boot
    bool failing{false};         // an attempt failed since the last success
    uint8_t tries{0};            // of the attempt in progress, else of the last failed one
    bool joinedNow{false};       // in progress: joined the router, waiting for an IP
    bool joined{false};          // last failed attempt got as far as joining
    uint8_t reason{0};           // its last reason, 0 when time ran out
    uint8_t codes[wifi::Attempt::kTrailMax]{};
    uint8_t codeCount{0};
    uint32_t retryInMs{0};       // waiting: time to the next round
    bool scanDriverFailed{false};  // the driver reported the last scan as failed
    int32_t driverError{0};        // last esp_err_t the driver returned (0: none)
    const char* driverStep{""};    // for what: "busca" or "conexão"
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
  // With Bluetooth on the power saving stays on: the driver aborts otherwise.
  // Call it before turning Bluetooth on and after turning it off.
  void setBluetooth(bool on);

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
  Diag diag() const;
  // Advice for the user from diag() (empty lines when there is none).
  wifi::Advice advice() const;
  // Multi-line report for the consoles; `withName` false leaves the network
  // name out (diagnostic report and system log).
  size_t formatDiag(char* out, size_t capacity, bool withName) const;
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
    int32_t channel;  // 0: not seen in the scan, tried by name
    int32_t rssi;
    uint8_t auth;
  };
  static constexpr uint8_t kLogLines = 4;
  static constexpr size_t kLogLineMax = 128;

  void load();
  bool save();
  int8_t findKnown(const char* ssid) const;
  void startScan();
  void collectScan(int16_t found);
  bool beginBestCandidate();
  // esp_wifi_connect() with its error kept; `fresh` false leaves the
  // current association first (a retry).
  bool startConnect(bool fresh);
  void enterIdle(uint32_t delayMs);
  void roundFailed();
  void radioOn();
  void readEvents();
  void attemptFailed();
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
  bool scanDone_{false};  // the driver's SCAN_DONE for the scan in progress
  uint8_t failedRounds_{0};  // in a row; odd rounds do not pin the access point
  char currentSsid_[kSsidMax + 1]{};
  uint8_t currentCandidate_{0};

  wifi::Attempt attempt_;
  uint32_t eventsRead_{0};
  Diag diag_;
  uint16_t drops_{0};
  uint8_t lastReason_{0};
  bool lowPower_{false};
  bool bluetooth_{false};

  char log_[kLogLines][kLogLineMax]{};
  uint8_t logHead_{0};
  uint8_t logCount_{0};
};
