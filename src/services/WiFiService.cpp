#include "services/WiFiService.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <stdarg.h>

namespace {
constexpr const char* kNamespace = "tembed-wifi";
constexpr uint32_t kBackoffMinMs = 5000;
constexpr uint32_t kBackoffMaxMs = 60000;
constexpr uint32_t kQuickReconnectMs = 2000;

void copyBounded(char* destination, size_t capacity, const char* source) {
  strncpy(destination, source == nullptr ? "" : source, capacity - 1);
  destination[capacity - 1] = '\0';
}

void ssidKey(char* key, uint8_t index) {
  snprintf(key, 4, "s%u", index);
}

void passwordKey(char* key, uint8_t index) {
  snprintf(key, 4, "p%u", index);
}

// Station disconnect events, written by the Wi-Fi event task and read by
// tick() in the main loop.
portMUX_TYPE dropMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t dropSeq = 0;
uint8_t dropReason = 0;
uint32_t dropMs = 0;

void onStaDisconnected(arduino_event_t* event) {
  if (event == nullptr) return;
  const uint8_t reason = event->event_info.wifi_sta_disconnected.reason;
  const uint32_t now = millis();
  portENTER_CRITICAL(&dropMux);
  ++dropSeq;
  dropReason = reason;
  dropMs = now;
  portEXIT_CRITICAL(&dropMux);
}
}  // namespace

void WiFiService::begin(bool autoConnect) {
  // Credentials are owned by this service's NVS namespace; the driver must not
  // keep its own copy and must not reconnect behind the state machine's back.
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  // Applied by the core when the station starts; changed by setLowPower().
  WiFi.setSleep(WIFI_PS_NONE);
  static bool eventRegistered = false;
  if (!eventRegistered) {
    WiFi.onEvent(onStaDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    eventRegistered = true;
  }
  load();
  if (!autoConnect) {
    autoConnect_ = false;
    WiFi.mode(WIFI_OFF);
    state_ = State::kDisabled;
    stateSince_ = millis();
    Serial.println("Wi-Fi: modo de segurança; conecte pelas Configurações");
    return;
  }
  autoConnect_ = true;
  if (knownCount_ == 0) {
    WiFi.mode(WIFI_OFF);
    state_ = State::kOff;
    stateSince_ = millis();
    Serial.println("Wi-Fi: nenhuma rede conhecida; radio desligado");
    return;
  }
  Serial.printf("Wi-Fi: %u rede(s) conhecida(s); procurando\n", knownCount_);
  WiFi.mode(WIFI_STA);
  startScan();
}

void WiFiService::load() {
  knownCount_ = 0;
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) {
    return;  // namespace does not exist yet: nothing configured
  }
  const uint8_t stored = min<uint8_t>(prefs.getUChar("count", 0), kMaxKnown);
  char key[4];
  for (uint8_t index = 0; index < stored; ++index) {
    Known& entry = known_[knownCount_];
    ssidKey(key, index);
    const String ssid = prefs.getString(key, "");
    passwordKey(key, index);
    const String password = prefs.getString(key, "");
    if (ssid.length() == 0 || ssid.length() > kSsidMax || password.length() > kPasswordMax) {
      continue;
    }
    copyBounded(entry.ssid, sizeof(entry.ssid), ssid.c_str());
    copyBounded(entry.password, sizeof(entry.password), password.c_str());
    ++knownCount_;
  }
  prefs.end();
}

bool WiFiService::save() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) {
    return false;
  }
  bool ok = prefs.clear();
  char key[4];
  for (uint8_t index = 0; ok && index < knownCount_; ++index) {
    ssidKey(key, index);
    ok = prefs.putString(key, known_[index].ssid) > 0;
    passwordKey(key, index);
    // An open network has an empty password; putString returns 0 for it.
    prefs.putString(key, known_[index].password);
  }
  ok = ok && prefs.putUChar("count", knownCount_) == 1;
  prefs.end();
  return ok;
}

int8_t WiFiService::findKnown(const char* ssid) const {
  for (uint8_t index = 0; index < knownCount_; ++index) {
    if (strcmp(known_[index].ssid, ssid) == 0) {
      return static_cast<int8_t>(index);
    }
  }
  return -1;
}

WiFiService::AddResult WiFiService::addNetwork(const char* ssid, const char* password) {
  const size_t ssidLength = ssid == nullptr ? 0 : strlen(ssid);
  const size_t passwordLength = password == nullptr ? 0 : strlen(password);
  // WPA/WPA2 passphrases are 8-63 characters (64 for a raw hex PSK); empty
  // means an open network.
  if (ssidLength == 0 || ssidLength > kSsidMax || passwordLength > kPasswordMax ||
      (passwordLength > 0 && passwordLength < 8)) {
    return AddResult::kInvalid;
  }

  int8_t index = findKnown(ssid);
  const bool updating = index >= 0;
  if (!updating) {
    if (knownCount_ >= kMaxKnown) {
      return AddResult::kFull;
    }
    index = static_cast<int8_t>(knownCount_++);
  }
  copyBounded(known_[index].ssid, sizeof(known_[index].ssid), ssid);
  copyBounded(known_[index].password, sizeof(known_[index].password), password);
  if (!save()) {
    load();  // roll back to what NVS really holds
    return AddResult::kStorageError;
  }
  if (!connected()) {
    connectNow();
  }
  return updating ? AddResult::kUpdated : AddResult::kAdded;
}

bool WiFiService::forgetNetwork(const char* ssid) {
  const int8_t index = findKnown(ssid);
  if (index < 0) {
    return false;
  }
  for (uint8_t next = index; next + 1 < knownCount_; ++next) {
    known_[next] = known_[next + 1];
  }
  --knownCount_;
  memset(&known_[knownCount_], 0, sizeof(Known));
  save();
  for (uint8_t i = 0; i < scanCount_; ++i) {
    if (strcmp(scan_[i].ssid, ssid) == 0) scan_[i].known = false;
  }
  if (strcmp(currentSsid_, ssid) == 0) {
    WiFi.disconnect();
    currentSsid_[0] = '\0';
    if (knownCount_ == 0) {
      WiFi.mode(WIFI_OFF);
      state_ = State::kOff;
      stateSince_ = millis();
    } else {
      enterIdle(kQuickReconnectMs);
    }
  }
  return true;
}

uint8_t WiFiService::knownCount() const {
  return knownCount_;
}

const char* WiFiService::knownSsid(uint8_t index) const {
  return index < knownCount_ ? known_[index].ssid : "";
}

bool WiFiService::configured() const {
  return knownCount_ > 0;
}

void WiFiService::requestScan() {
  userScanPending_ = true;
}

void WiFiService::connectNow() {
  autoConnect_ = true;
  backoffMs_ = 0;
  if (knownCount_ == 0 || connected()) {
    return;
  }
  if (state_ != State::kScanning && state_ != State::kConnecting) {
    WiFi.mode(WIFI_STA);
    startScan();
  }
}

void WiFiService::setLowPower(bool lowPower) {
  if (lowPower == lowPower_) return;
  lowPower_ = lowPower;
  // With the radio off this only stores the choice for the next start.
  WiFi.setSleep(lowPower ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
}

void WiFiService::disconnect() {
  autoConnect_ = false;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  currentSsid_[0] = '\0';
  state_ = State::kDisabled;
  stateSince_ = millis();
}

void WiFiService::startScan() {
  userScanPending_ = false;
  if (WiFi.getMode() == WIFI_OFF) {
    WiFi.mode(WIFI_STA);
  }
  WiFi.scanDelete();
  // Asynchronous, includes hidden networks = false, passive = false.
  scanStartFailed_ = WiFi.scanNetworks(true, false) == WIFI_SCAN_FAILED;
  if (scanStartFailed_) Serial.println("Wi-Fi: a busca não começou");
  state_ = State::kScanning;
  stateSince_ = millis();
}

// Address and channel of scan entry `item`; channel 0 when unknown (then the
// connection does not pin the access point).
static void copyAccessPoint(WiFiService::ScanResult& result, int16_t item) {
  const uint8_t* bssid = WiFi.BSSID(static_cast<uint8_t>(item));
  if (bssid == nullptr) {
    memset(result.bssid, 0, sizeof(result.bssid));
    result.channel = 0;
    return;
  }
  memcpy(result.bssid, bssid, sizeof(result.bssid));
  result.channel = WiFi.channel(static_cast<uint8_t>(item));
}

void WiFiService::collectScan(int16_t found) {
  scanCount_ = 0;
  for (int16_t i = 0; i < found && scanCount_ < kMaxScanResults; ++i) {
    const String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) {
      continue;
    }
    // Keep only the strongest access point of each SSID.
    bool duplicate = false;
    for (uint8_t j = 0; j < scanCount_; ++j) {
      if (strcmp(scan_[j].ssid, ssid.c_str()) == 0) {
        if (WiFi.RSSI(i) > scan_[j].rssi) {
          scan_[j].rssi = WiFi.RSSI(i);
          copyAccessPoint(scan_[j], i);
        }
        duplicate = true;
        break;
      }
    }
    if (duplicate) {
      continue;
    }
    ScanResult& result = scan_[scanCount_++];
    copyBounded(result.ssid, sizeof(result.ssid), ssid.c_str());
    result.rssi = WiFi.RSSI(i);
    result.secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    result.known = findKnown(result.ssid) >= 0;
    copyAccessPoint(result, i);
  }
  // Strongest first.
  for (uint8_t i = 1; i < scanCount_; ++i) {
    for (uint8_t j = i; j > 0 && scan_[j].rssi > scan_[j - 1].rssi; --j) {
      const ScanResult swap = scan_[j];
      scan_[j] = scan_[j - 1];
      scan_[j - 1] = swap;
    }
  }
  scanCompletedAt_ = millis();
  WiFi.scanDelete();

  // Connection candidates: known networks that are visible, strongest first.
  candidateCount_ = 0;
  candidateNext_ = 0;
  for (uint8_t i = 0; i < scanCount_ && candidateCount_ < kMaxKnown; ++i) {
    const int8_t index = findKnown(scan_[i].ssid);
    if (index >= 0) {
      Candidate& candidate = candidates_[candidateCount_++];
      candidate.known = index;
      memcpy(candidate.bssid, scan_[i].bssid, sizeof(candidate.bssid));
      candidate.channel = scan_[i].channel;
    }
  }
  visibleCandidates_ = candidateCount_;
  // Saved networks the scan did not show (hidden network, scan that failed
  // or missed it) are still tried, by name: the driver searches for them.
  for (uint8_t k = 0; k < knownCount_ && candidateCount_ < kMaxKnown; ++k) {
    bool seen = false;
    for (uint8_t c = 0; c < visibleCandidates_; ++c) {
      if (candidates_[c].known == static_cast<int8_t>(k)) seen = true;
    }
    if (seen) continue;
    Candidate& candidate = candidates_[candidateCount_++];
    candidate.known = static_cast<int8_t>(k);
    memset(candidate.bssid, 0, sizeof(candidate.bssid));
    candidate.channel = 0;
  }
}

bool WiFiService::beginBestCandidate() {
  if (candidateNext_ >= candidateCount_) {
    return false;
  }
  const Candidate& candidate = candidates_[candidateNext_++];
  const Known& entry = known_[candidate.known];
  copyBounded(currentSsid_, sizeof(currentSsid_), entry.ssid);
  const char* password = entry.password[0] == '\0' ? nullptr : entry.password;
  // Straight to the strongest access point seen in the scan; after a failed
  // round, let the driver search (the router may have changed channel).
  const bool pinned = failedRounds_ % 2 == 0 && candidate.channel > 0;
  Serial.printf("Wi-Fi: conectando a \"%s\"%s\n", entry.ssid, pinned ? "" : " (busca do driver)");
  stateSince_ = millis();
  attempt_.start(stateSince_);
  if (pinned) {
    Serial.printf("Wi-Fi: ponto de acesso %02X:%02X:%02X:%02X:%02X:%02X, canal %ld\n", candidate.bssid[0],
                  candidate.bssid[1], candidate.bssid[2], candidate.bssid[3], candidate.bssid[4],
                  candidate.bssid[5], static_cast<long>(candidate.channel));
    WiFi.begin(entry.ssid, password, candidate.channel, candidate.bssid);
  } else {
    WiFi.begin(entry.ssid, password);
  }
  state_ = State::kConnecting;
  return true;
}

void WiFiService::roundFailed() {
  if (failedRounds_ < 255) ++failedRounds_;
  backoffMs_ = backoffMs_ == 0 ? kBackoffMinMs : min(backoffMs_ * 2, kBackoffMaxMs);
  logLine("nenhuma rede salva conectou; nova tentativa em %lu s", static_cast<unsigned long>(backoffMs_ / 1000));
  enterIdle(backoffMs_);
}

void WiFiService::readDropEvents() {
  portENTER_CRITICAL(&dropMux);
  const uint32_t seq = dropSeq;
  const uint8_t reason = dropReason;
  const uint32_t at = dropMs;
  portEXIT_CRITICAL(&dropMux);
  if (seq == dropSeqSeen_) return;
  dropSeqSeen_ = seq;
  // Only the latest event is kept; for the attempt in progress it is the one
  // that matters.
  if (!wifi::voluntary(reason)) lastReason_ = reason;
  Serial.printf("Wi-Fi: desconectado, motivo %u (%s)\n", reason, wifi::reasonLabel(reason));
  if (state_ == State::kConnecting) attempt_.drop(reason, at);
}

void WiFiService::logLine(const char* format, ...) {
  char* line = log_[(logHead_ + logCount_) % kLogLines];
  va_list args;
  va_start(args, format);
  vsnprintf(line, kLogLineMax, format, args);
  va_end(args);
  if (logCount_ < kLogLines) {
    ++logCount_;
  } else {
    logHead_ = (logHead_ + 1) % kLogLines;  // full: the oldest line goes
  }
}

bool WiFiService::takeLogLine(char* out, size_t capacity) {
  if (logCount_ == 0 || capacity == 0) return false;
  copyBounded(out, capacity, log_[logHead_]);
  logHead_ = (logHead_ + 1) % kLogLines;
  --logCount_;
  return true;
}

void WiFiService::enterIdle(uint32_t delayMs) {
  state_ = State::kIdle;
  stateSince_ = millis();
  idleUntil_ = stateSince_ + delayMs;
}

void WiFiService::tick() {
  readDropEvents();
  const uint32_t now = millis();
  switch (state_) {
    case State::kOff:
    case State::kDisabled:
      if (userScanPending_) {
        startScan();
      }
      break;

    case State::kIdle:
      if (userScanPending_ || static_cast<int32_t>(now - idleUntil_) >= 0) {
        startScan();
      }
      break;

    case State::kScanning: {
      const int16_t found = WiFi.scanComplete();
      // -2 before our limit may be only the core's own 6 s limit
      // (wifi::scanStep).
      if (wifi::scanStep(found, scanStartFailed_, now - stateSince_) == wifi::ScanStep::kWait) {
        break;
      }
      if (found >= 0) {
        Serial.printf("Wi-Fi: busca com %d rede(s) em %lu ms\n", static_cast<int>(found),
                      static_cast<unsigned long>(now - stateSince_));
      } else {
        // Stop it, or the connection attempt below finds the radio busy.
        esp_wifi_scan_stop();
        logLine("a busca de redes não terminou em %lu s (%d)", static_cast<unsigned long>((now - stateSince_) / 1000),
                static_cast<int>(found));
      }
      collectScan(found > 0 ? found : 0);
      if (WiFi.status() == WL_CONNECTED) {
        state_ = State::kConnected;
        stateSince_ = now;
        break;
      }
      if (!autoConnect_ || knownCount_ == 0) {
        WiFi.mode(WIFI_OFF);
        state_ = knownCount_ == 0 ? State::kOff : State::kDisabled;
        stateSince_ = now;
        break;
      }
      if (visibleCandidates_ == 0) {
        logLine("busca: %d rede(s), nenhuma salva à vista; tentando pelo nome (rede oculta?)",
                static_cast<int>(found > 0 ? found : 0));
      }
      if (!beginBestCandidate()) {
        roundFailed();
      }
      break;
    }

    case State::kConnecting: {
      if (WiFi.status() == WL_CONNECTED) {
        backoffMs_ = 0;
        failedRounds_ = 0;
        state_ = State::kConnected;
        stateSince_ = now;
        Serial.printf("Wi-Fi: conectado a \"%s\", IP %s, %ld dBm, canal %ld\n", currentSsid_,
                      WiFi.localIP().toString().c_str(), static_cast<long>(WiFi.RSSI()),
                      static_cast<long>(WiFi.channel()));
        logLine("conectado · %ld dBm · canal %ld", static_cast<long>(WiFi.RSSI()),
                static_cast<long>(WiFi.channel()));
        break;
      }
      if (attempt_.failed(now)) {
        const uint8_t reason = attempt_.reason();
        Serial.printf("Wi-Fi: falha ao conectar a \"%s\" (%s)\n", currentSsid_,
                      reason != 0 ? wifi::reasonLabel(reason) : "tempo esgotado");
        logLine("falha ao conectar: %s", reason != 0 ? wifi::reasonLabel(reason) : "tempo esgotado");
        WiFi.disconnect();
        currentSsid_[0] = '\0';
        if (!beginBestCandidate()) {
          roundFailed();
        }
      }
      break;
    }

    case State::kConnected:
      if (WiFi.status() != WL_CONNECTED) {
        ++drops_;
        const uint32_t minutes = (now - stateSince_) / 60000;
        Serial.printf("Wi-Fi: conexao com \"%s\" perdida (%s)\n", currentSsid_, wifi::reasonLabel(lastReason_));
        logLine("conexão perdida depois de %lu min: %s", static_cast<unsigned long>(minutes),
                wifi::reasonLabel(lastReason_));
        currentSsid_[0] = '\0';
        enterIdle(kQuickReconnectMs);
      } else if (userScanPending_) {
        startScan();  // stays associated; returns to kConnected when done
      }
      break;
  }
}

WiFiService::State WiFiService::state() const {
  return state_;
}

const char* WiFiService::stateLabel() const {
  switch (state_) {
    case State::kOff:
      return "Desligado";
    case State::kIdle:
      return "Aguardando";
    case State::kScanning:
      return "Procurando";
    case State::kConnecting:
      return "Conectando";
    case State::kConnected:
      return "Conectado";
    case State::kDisabled:
      return "Offline";
  }
  return "?";
}

bool WiFiService::connected() const {
  return state_ == State::kConnected || (state_ == State::kScanning && WiFi.status() == WL_CONNECTED);
}

int32_t WiFiService::rssi() const {
  return connected() ? WiFi.RSSI() : 0;
}

const char* WiFiService::currentSsid() const {
  return currentSsid_;
}

String WiFiService::ipAddress() const {
  return connected() ? WiFi.localIP().toString() : String();
}

uint8_t WiFiService::scanCount() const {
  return scanCount_;
}

const WiFiService::ScanResult& WiFiService::scanResult(uint8_t index) const {
  return scan_[index < scanCount_ ? index : 0];
}

uint32_t WiFiService::scanCompletedAt() const {
  return scanCompletedAt_;
}

uint16_t WiFiService::dropCount() const {
  return drops_;
}

uint8_t WiFiService::lastReason() const {
  return lastReason_;
}
