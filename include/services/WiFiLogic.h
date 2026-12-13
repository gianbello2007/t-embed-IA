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

// Scans: the Arduino core (2.0.x) gives up on an asynchronous scan after
// 20 x 300 ms = 6 s and reports -2 (WIFI_SCAN_FAILED) while the radio is
// still scanning; scans of 6 to 10 s are common on a busy 2.4 GHz band.  We
// keep waiting for the result up to our own limit.
constexpr uint32_t kScanTimeoutMs = 20000;
enum class ScanStep : uint8_t { kWait, kDone, kGiveUp };

// found: WiFi.scanComplete() (networks found, -1 running, -2 failed or past
// the core's limit); startFailed: WiFi.scanNetworks() refused to start.
inline ScanStep scanStep(int16_t found, bool startFailed, uint32_t elapsedMs) {
  if (found >= 0) return ScanStep::kDone;
  if (startFailed || elapsedMs >= kScanTimeoutMs) return ScanStep::kGiveUp;
  return ScanStep::kWait;
}

constexpr uint32_t kConnectTimeoutMs = 15000;
// After a disconnect event the attempt is over unless the core's own
// one-time retry connects within this time.
constexpr uint32_t kDropGraceMs = 1500;

// One connection attempt.  The Arduino core (2.0.x) does not reset the
// status that WiFi.status() reports when WiFi.begin() starts a new attempt,
// so a failure from the previous attempt stays visible; the attempt is
// judged by the disconnect events that arrive after it began instead.
class Attempt {
 public:
  void start(uint32_t nowMs) {
    startMs_ = nowMs;
    dropped_ = false;
    reason_ = 0;
  }

  // A disconnect event from the driver, stamped when it arrived.
  void drop(uint8_t reason, uint32_t atMs) {
    if (voluntary(reason) || dropped_) return;
    if (static_cast<int32_t>(atMs - startMs_) < 0) return;  // from an earlier attempt
    dropped_ = true;
    dropMs_ = atMs;
    reason_ = reason;
  }

  bool failed(uint32_t nowMs) const {
    if (dropped_ && nowMs - dropMs_ >= kDropGraceMs) return true;
    return nowMs - startMs_ >= kConnectTimeoutMs;
  }

  // Why it failed: the driver's reason, or 0 for a timeout without one.
  uint8_t reason() const { return reason_; }

 private:
  uint32_t startMs_{0};
  uint32_t dropMs_{0};
  bool dropped_{false};
  uint8_t reason_{0};
};

}  // namespace wifi
