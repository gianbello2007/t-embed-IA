#include "services/WiFiService.h"

#include <Preferences.h>
#include <WiFi.h>

namespace {
constexpr const char* kNamespace = "tembed-wifi";
constexpr uint32_t kScanTimeoutMs = 15000;
constexpr uint32_t kConnectTimeoutMs = 15000;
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
}  // namespace

void WiFiService::begin(bool autoConnect) {
  // Credentials are owned by this service's NVS namespace; the driver must not
  // keep its own copy and must not reconnect behind the state machine's back.
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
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
  WiFi.scanNetworks(true, false);
  state_ = State::kScanning;
  stateSince_ = millis();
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
        scan_[j].rssi = max(scan_[j].rssi, WiFi.RSSI(i));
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
      candidates_[candidateCount_++] = index;
    }
  }
}

bool WiFiService::beginBestCandidate() {
  if (candidateNext_ >= candidateCount_) {
    return false;
  }
  const Known& entry = known_[candidates_[candidateNext_++]];
  copyBounded(currentSsid_, sizeof(currentSsid_), entry.ssid);
  Serial.printf("Wi-Fi: conectando a \"%s\"\n", entry.ssid);
  WiFi.begin(entry.ssid, entry.password[0] == '\0' ? nullptr : entry.password);
  state_ = State::kConnecting;
  stateSince_ = millis();
  return true;
}

void WiFiService::enterIdle(uint32_t delayMs) {
  state_ = State::kIdle;
  stateSince_ = millis();
  idleUntil_ = stateSince_ + delayMs;
}

void WiFiService::tick() {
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
      if (found == WIFI_SCAN_RUNNING && now - stateSince_ < kScanTimeoutMs) {
        break;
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
      if (!beginBestCandidate()) {
        backoffMs_ = backoffMs_ == 0 ? kBackoffMinMs : min(backoffMs_ * 2, kBackoffMaxMs);
        enterIdle(backoffMs_);
      }
      break;
    }

    case State::kConnecting: {
      const wl_status_t status = WiFi.status();
      if (status == WL_CONNECTED) {
        backoffMs_ = 0;
        state_ = State::kConnected;
        stateSince_ = now;
        Serial.printf("Wi-Fi: conectado a \"%s\", IP %s, %ld dBm\n", currentSsid_,
                      WiFi.localIP().toString().c_str(), static_cast<long>(WiFi.RSSI()));
        break;
      }
      const bool failedEarly = now - stateSince_ > 2000 &&
                               (status == WL_CONNECT_FAILED || status == WL_NO_SSID_AVAIL);
      if (failedEarly || now - stateSince_ >= kConnectTimeoutMs) {
        Serial.printf("Wi-Fi: falha ao conectar a \"%s\" (status %d)\n", currentSsid_,
                      static_cast<int>(status));
        WiFi.disconnect();
        currentSsid_[0] = '\0';
        if (!beginBestCandidate()) {
          backoffMs_ = backoffMs_ == 0 ? kBackoffMinMs : min(backoffMs_ * 2, kBackoffMaxMs);
          enterIdle(backoffMs_);
        }
      }
      break;
    }

    case State::kConnected:
      if (WiFi.status() != WL_CONNECTED) {
        Serial.printf("Wi-Fi: conexao com \"%s\" perdida\n", currentSsid_);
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
