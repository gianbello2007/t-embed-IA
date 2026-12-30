#pragma once

#include <stdint.h>

// Wi-Fi connection logic that does not need the radio (tested on the
// computer by tests/host/test_wifi.cpp).
namespace wifi {

// Disconnect reasons reported by the driver (wifi_err_reason_t, ESP-IDF 4.4).
enum Reason : uint8_t {
  kUnspecified = 1,
  kAuthExpire = 2,
  kAuthLeave = 3,
  kAssocExpire = 4,
  kAssocTooMany = 5,
  kNotAuthed = 6,
  kNotAssoced = 7,
  kAssocLeave = 8,
  kFourWayHandshakeTimeout = 15,
  kBeaconTimeout = 200,
  kNoApFound = 201,
  kAuthFail = 202,
  kAssocFail = 203,
  kHandshakeTimeout = 204,
  kConnectionFail = 205,
};

// Short description in Portuguese, for the log, the settings page and the
// diagnostic report.
inline const char* reasonLabel(uint8_t reason) {
  switch (reason) {
    case kAuthExpire:
      return "autenticação expirou";
    case kAuthLeave:
    case kNotAuthed:
    case kNotAssoced:
      return "o roteador desconectou";
    case kAssocExpire:
      return "o roteador expirou a conexão";
    case kAssocTooMany:
      return "roteador cheio";
    case kAssocLeave:
      return "desconectado pelo aparelho";
    case kFourWayHandshakeTimeout:
    case kHandshakeTimeout:
      return "senha recusada ou sinal fraco";
    case kBeaconTimeout:
      return "sinal do roteador perdido";
    case kNoApFound:
      return "rede não encontrada";
    case kAuthFail:
      return "senha incorreta";
    case kAssocFail:
      return "o roteador recusou a conexão";
    case kConnectionFail:
      return "falha de conexão";
    case 0:
      return "nenhuma";
    default:
      return "outro motivo";
  }
}

// We asked for it (WiFi.disconnect(), or WiFi.begin() replacing the
// configuration): not a failure of the attempt in progress.
inline bool voluntary(uint8_t reason) {
  return reason == kAssocLeave;
}

// Scans: the firmware starts them itself (esp_wifi_scan_start) and waits
// for the driver's SCAN_DONE up to its own limit.  The Arduino core (2.0.x)
// reported -2 (WIFI_SCAN_FAILED) after 20 x 300 ms = 6 s while the radio
// was still scanning (seen in the board's log, rc.4).
constexpr uint32_t kScanTimeoutMs = 20000;
enum class ScanStep : uint8_t { kWait, kDone, kGiveUp };

// found: networks found once SCAN_DONE arrived, else negative (running);
// startFailed: esp_wifi_scan_start() refused to start.
inline ScanStep scanStep(int16_t found, bool startFailed, uint32_t elapsedMs) {
  if (found >= 0) return ScanStep::kDone;
  if (startFailed || elapsedMs >= kScanTimeoutMs) return ScanStep::kGiveUp;
  return ScanStep::kWait;
}

// Security of a network seen in a scan (wifi_auth_mode_t, ESP-IDF 4.4).
enum Auth : uint8_t {
  kOpen = 0,
  kWep = 1,
  kWpaPsk = 2,
  kWpa2Psk = 3,
  kWpaWpa2Psk = 4,
  kWpa2Enterprise = 5,
  kWpa3Psk = 6,
  kWpa2Wpa3Psk = 7,
  kWapiPsk = 8,
};

inline const char* authLabel(uint8_t auth) {
  switch (auth) {
    case kOpen:
      return "aberta";
    case kWep:
      return "WEP";
    case kWpaPsk:
      return "WPA";
    case kWpa2Psk:
      return "WPA2";
    case kWpaWpa2Psk:
      return "WPA/WPA2";
    case kWpa2Enterprise:
      return "WPA2 Enterprise";
    case kWpa3Psk:
      return "WPA3";
    case kWpa2Wpa3Psk:
      return "WPA2/WPA3";
    case kWapiPsk:
      return "WAPI";
    default:
      return "outra";
  }
}

// What the firmware can join with a saved name and password: WEP (we only
// accept WPA and up), Enterprise (needs a user name) and WAPI are not.
inline bool authSupported(uint8_t auth) {
  return auth != kWep && auth != kWpa2Enterprise && auth != kWapiPsk;
}

// A connection attempt makes several tries, as the Bruce firmware gets from
// the core's automatic reconnection: many routers turn down the first
// association after the station left (reasons 2, 15 or 205) and accept the
// next one.  rc.4 and rc.5 made a single try per attempt, so a router like
// that never let the board in.
constexpr uint32_t kAttemptTimeoutMs = 25000;  // all tries of one attempt
constexpr uint32_t kDhcpTimeoutMs = 15000;     // joined the router, waiting for an IP
constexpr uint32_t kRetryDelayMs = 1500;       // quiet time after a failure before the next try
constexpr uint8_t kMaxTries = 4;

// One connection attempt.  The Arduino core (2.0.x) does not reset the
// status that WiFi.status() reports when WiFi.begin() starts a new attempt,
// so a failure from the previous attempt stays visible; the attempt is
// judged by the driver events that arrive after it began instead.
class Attempt {
 public:
  static constexpr uint8_t kTrailMax = 6;

  void start(uint32_t nowMs) {
    startMs_ = nowMs;
    tries_ = 1;
    joined_ = false;
    everJoined_ = false;
    pendingDrop_ = false;
    reason_ = 0;
    trailCount_ = 0;
  }

  // The driver joined the router (STA_CONNECTED); the key exchange and DHCP
  // come next.
  void joined(uint32_t atMs) {
    if (before(atMs)) return;
    joined_ = true;
    everJoined_ = true;
    joinedMs_ = atMs;
    pendingDrop_ = false;
  }

  // A disconnect event from the driver, stamped when it arrived.
  void drop(uint8_t reason, uint32_t atMs) {
    if (voluntary(reason) || before(atMs)) return;
    joined_ = false;
    pendingDrop_ = true;
    dropMs_ = atMs;
    reason_ = reason;
    if (trailCount_ < kTrailMax) trail_[trailCount_++] = reason;
  }

  // The driver refused to start the association (esp_wifi_connect() did
  // not return ESP_OK): no event will come, so try again after the same
  // quiet time.  The reason and the trail keep the driver's own codes.
  void refused(uint32_t atMs) {
    if (before(atMs)) return;
    joined_ = false;
    pendingDrop_ = true;
    dropMs_ = atMs;
  }

  // True when the caller should try again now (esp_wifi_connect()); counts
  // the try.  The quiet time leaves room for the core's own one-time retry
  // after the first failure since boot.
  bool retryDue(uint32_t nowMs) {
    if (!pendingDrop_ || tries_ >= kMaxTries || pastDeadline(nowMs)) return false;
    if (nowMs - dropMs_ < kRetryDelayMs) return false;
    pendingDrop_ = false;
    ++tries_;
    return true;
  }

  bool failed(uint32_t nowMs) const {
    if (pendingDrop_ && tries_ >= kMaxTries && nowMs - dropMs_ >= kRetryDelayMs) return true;
    return pastDeadline(nowMs);
  }

  // The driver's latest reason, or 0 when there was none (time ran out).
  uint8_t reason() const { return reason_; }
  uint8_t tries() const { return tries_; }
  // Joined the router right now, waiting for the key exchange and an IP.
  bool isJoined() const { return joined_; }
  // Got as far as joining the router at least once (then a timeout without
  // a reason means no IP address from DHCP).
  bool everJoined() const { return everJoined_; }
  uint8_t trailCount() const { return trailCount_; }
  uint8_t trail(uint8_t index) const { return index < trailCount_ ? trail_[index] : 0; }

 private:
  bool before(uint32_t atMs) const { return static_cast<int32_t>(atMs - startMs_) < 0; }

  bool pastDeadline(uint32_t nowMs) const {
    if (nowMs - startMs_ < kAttemptTimeoutMs) return false;
    // Joined and waiting for an address: DHCP gets its own time.
    return !joined_ || nowMs - joinedMs_ >= kDhcpTimeoutMs;
  }

  uint32_t startMs_{0};
  uint32_t dropMs_{0};
  uint32_t joinedMs_{0};
  uint8_t tries_{0};
  bool joined_{false};
  bool everJoined_{false};
  bool pendingDrop_{false};
  uint8_t reason_{0};
  uint8_t trail_[kTrailMax]{};
  uint8_t trailCount_{0};
};

// What the last scan and attempts showed, for the advice on the diagnostic
// page.
struct Findings {
  bool scanFinished{false};  // the last scan delivered its results
  bool savedSeen{false};     // a saved network was in them
  int32_t rssi{0};           // of the strongest saved network seen
  uint8_t auth{kWpa2Psk};    // its security
  bool attempted{false};     // an attempt failed since the last success
  bool joined{false};        // that attempt got as far as joining the router
  uint8_t reason{0};         // its last reason, 0 when time ran out
};

// Up to three short lines (they fit the screen), "" when unused.
struct Advice {
  const char* lines[3];
};

inline Advice advise(const Findings& f) {
  if (f.scanFinished && !f.savedSeen) {
    return {{"Sua rede não apareceu na busca.", "O T-Embed só enxerga 2,4 GHz:", "ligue essa banda no roteador."}};
  }
  if (f.savedSeen && !authSupported(f.auth)) {
    return {{"Segurança da rede não suportada.", "Use WPA2 ou WPA2/WPA3", "no roteador."}};
  }
  if (!f.attempted) return {{"", "", ""}};
  if (f.savedSeen && f.rssi < -80) {
    return {{"Sinal muito fraco.", "Aproxime o T-Embed do roteador.", ""}};
  }
  switch (f.reason) {
    case kAuthFail:
    case kFourWayHandshakeTimeout:
    case kHandshakeTimeout:
      return {{"O roteador recusou a senha.", "Confira maiúsculas, espaços e", "símbolos; salve a rede de novo."}};
    case kNoApFound:
      return {{"O roteador não respondeu.", "Se ele usa só WPA3, mude", "para WPA2/WPA3."}};
    case kAssocTooMany:
      return {{"O roteador está cheio.", "Desconecte outro aparelho.", ""}};
    case 0:
      if (f.joined) {
        return {{"Entrou na rede mas ficou sem IP.", "Reinicie o roteador e veja se", "há filtro de MAC ou limite."}};
      }
      break;
    default:
      break;
  }
  return {{"Não conectou.", "Reinicie o roteador e o T-Embed.", ""}};
}

}  // namespace wifi
