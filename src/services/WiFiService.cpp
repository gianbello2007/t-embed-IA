#include "services/WiFiService.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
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

// Station events, written by the Wi-Fi event task and read in order by
// tick() in the main loop.  A small ring, so that "joined" followed at once
// by "disconnected" is not lost.
enum : uint8_t { kEventDrop, kEventJoined, kEventScanDone };
struct DriverEventSlot {
  uint8_t type;
  uint8_t reason;
  uint32_t ms;
};
constexpr uint32_t kEventSlots = 8;
portMUX_TYPE eventMux = portMUX_INITIALIZER_UNLOCKED;
DriverEventSlot eventRing[kEventSlots];
uint32_t eventsWritten = 0;

void pushEvent(uint8_t type, uint8_t reason) {
  const uint32_t now = millis();
  portENTER_CRITICAL(&eventMux);
  DriverEventSlot& slot = eventRing[eventsWritten % kEventSlots];
  slot.type = type;
  slot.reason = reason;
  slot.ms = now;
  ++eventsWritten;
  portEXIT_CRITICAL(&eventMux);
}

void onStaDisconnected(arduino_event_t* event) {
  if (event == nullptr) return;
  pushEvent(kEventDrop, event->event_info.wifi_sta_disconnected.reason);
}

void onStaConnected(arduino_event_t*) {
  pushEvent(kEventJoined, 0);
}

// After the core stored the results (its own handler runs first).
void onScanDone(arduino_event_t* event) {
  if (event == nullptr) return;
  pushEvent(kEventScanDone, event->event_info.wifi_scan_done.status == 0 ? 0 : 1);
}

void formatCodes(const uint8_t* codes, uint8_t count, char* out, size_t capacity) {
  size_t used = 0;
  out[0] = '\0';
  for (uint8_t i = 0; i < count && used + 1 < capacity; ++i) {
    const int written = snprintf(out + used, capacity - used, i == 0 ? "%u" : ", %u", codes[i]);
    if (written < 0) break;
    used += static_cast<size_t>(written);
  }
}
}  // namespace

void WiFiService::begin(bool autoConnect) {
  // Credentials are owned by this service's NVS namespace; the driver must not
  // keep its own copy and must not reconnect behind the state machine's back.
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  // Applied by the core when the station starts; changed by setLowPower().
  WiFi.setSleep(WIFI_PS_NONE);
  // The core's default minimum is WPA2: routers still on WPA (TKIP) were
  // left out with "rede não encontrada".  WEP stays out.
  WiFi.setMinSecurity(WIFI_AUTH_WPA_PSK);
  static bool eventRegistered = false;
  if (!eventRegistered) {
    WiFi.onEvent(onStaDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    WiFi.onEvent(onStaConnected, ARDUINO_EVENT_WIFI_STA_CONNECTED);
    WiFi.onEvent(onScanDone, ARDUINO_EVENT_WIFI_SCAN_DONE);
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
  startScan();
}

void WiFiService::radioOn() {
  if ((WiFi.getMode() & WIFI_MODE_STA) != 0) return;
  WiFi.mode(WIFI_STA);
  // Brazil (Anatel): channels 1 to 13.  The driver starts in "world safe"
  // mode, which only listens on 12 and 13 and does not transmit there until
  // a router announces its country; a router on 12 or 13 could not be
  // joined.  AUTO adopts the router's own country once connected.
  wifi_country_t country;
  memset(&country, 0, sizeof(country));
  memcpy(country.cc, "BR", 3);
  country.schan = 1;
  country.nchan = 13;
  country.max_tx_power = 20;
  country.policy = WIFI_COUNTRY_POLICY_AUTO;
  if (esp_wifi_set_country(&country) != ESP_OK) Serial.println("Wi-Fi: país BR não aplicado");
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
  diag_.savedSeen = false;  // its name pointed into the list that just moved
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
  // A scan in progress ends in an attempt with the current list anyway.
  if (state_ == State::kScanning) return;
  // An attempt in progress may be using a password that was just changed:
  // start over, with a fresh scan.
  if (state_ == State::kConnecting) {
    WiFi.disconnect();
    currentSsid_[0] = '\0';
  }
  startScan();
}

void WiFiService::setLowPower(bool lowPower) {
  if (lowPower == lowPower_) return;
  lowPower_ = lowPower;
  // With the radio off this only stores the choice for the next start.
  WiFi.setSleep(lowPower_ || bluetooth_ ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
}

void WiFiService::setBluetooth(bool on) {
  bluetooth_ = on;
  WiFi.setSleep(lowPower_ || bluetooth_ ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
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
  radioOn();
  // Frees the previous results and clears the core's "scan done" flag.
  WiFi.scanDelete();
  // Our own request, every field set.  The core's scanNetworks() (2.0.17)
  // fills a wifi_scan_config_t on the stack without clearing it, so
  // scan_time.passive and home_chan_dwell_time hold whatever was on the
  // stack.  The driver listens that long on every channel it scans
  // passively (12 and 13 by default), up to 1.5 s each per the IDF
  // documentation; likely why every scan in the board's log ran past the
  // core's 6 s limit.  Espressif fixed the same bug in core 3.x
  // (arduino-esp32 PR 10282), the core Bruce is built on.
  wifi_scan_config_t config;
  memset(&config, 0, sizeof(config));
  config.show_hidden = false;
  config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
  config.scan_time.active.min = 100;
  config.scan_time.active.max = 300;
  config.scan_time.passive = 360;  // the driver's own default
  scanDone_ = false;
  stateSince_ = millis();
  esp_err_t err = esp_wifi_scan_start(&config, false);
  if (err == ESP_ERR_WIFI_STATE && state_ != State::kConnected) {
    // The driver is still trying to join a network: leave it, then scan.
    esp_wifi_disconnect();
    err = esp_wifi_scan_start(&config, false);
  }
  scanStartFailed_ = err != ESP_OK;
  if (scanStartFailed_) {
    diag_.driverError = err;
    diag_.driverStep = "busca";
    Serial.printf("Wi-Fi: a busca não começou (%s)\n", esp_err_to_name(err));
  }
  state_ = State::kScanning;
}

// Address and channel of scan entry `item`; channel 0 when unknown (then the
// connection does not pin the access point).
static void copyAccessPoint(uint8_t* bssidOut, int32_t& channelOut, int16_t item) {
  const uint8_t* bssid = WiFi.BSSID(static_cast<uint8_t>(item));
  if (bssid == nullptr) {
    memset(bssidOut, 0, 6);
    channelOut = 0;
    return;
  }
  memcpy(bssidOut, bssid, 6);
  channelOut = WiFi.channel(static_cast<uint8_t>(item));
}

void WiFiService::collectScan(int16_t found) {
  // Networks for the screen: the strongest access point of each name, the
  // kMaxScanResults strongest names out of everything heard (a busy block
  // of flats easily has 30).
  scanCount_ = 0;
  for (int16_t i = 0; i < found; ++i) {
    const String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) continue;
    const int32_t rssi = WiFi.RSSI(i);
    int16_t slot = -1;
    for (uint8_t j = 0; j < scanCount_; ++j) {
      if (strcmp(scan_[j].ssid, ssid.c_str()) == 0) {
        slot = rssi > scan_[j].rssi ? j : -2;
        break;
      }
    }
    if (slot == -2) continue;  // a weaker access point of a listed network
    if (slot == -1) {
      if (scanCount_ < kMaxScanResults) {
        slot = scanCount_++;
      } else {
        uint8_t weakest = 0;
        for (uint8_t j = 1; j < scanCount_; ++j) {
          if (scan_[j].rssi < scan_[weakest].rssi) weakest = j;
        }
        if (rssi <= scan_[weakest].rssi) continue;
        slot = weakest;
      }
    }
    ScanResult& result = scan_[slot];
    copyBounded(result.ssid, sizeof(result.ssid), ssid.c_str());
    result.rssi = rssi;
    result.auth = static_cast<uint8_t>(WiFi.encryptionType(i));
    result.secure = result.auth != wifi::kOpen;
    result.known = findKnown(result.ssid) >= 0;
    copyAccessPoint(result.bssid, result.channel, i);
  }
  // Strongest first.
  for (uint8_t i = 1; i < scanCount_; ++i) {
    for (uint8_t j = i; j > 0 && scan_[j].rssi > scan_[j - 1].rssi; --j) {
      const ScanResult swap = scan_[j];
      scan_[j] = scan_[j - 1];
      scan_[j - 1] = swap;
    }
  }

  // Connection candidates: every saved network heard, at its strongest
  // access point, strongest first, whether or not it made the screen list.
  candidateCount_ = 0;
  candidateNext_ = 0;
  for (int16_t i = 0; i < found; ++i) {
    const String ssid = WiFi.SSID(i);
    const int8_t index = ssid.length() == 0 ? -1 : findKnown(ssid.c_str());
    if (index < 0) continue;
    const int32_t rssi = WiFi.RSSI(i);
    Candidate* candidate = nullptr;
    for (uint8_t c = 0; c < candidateCount_; ++c) {
      if (candidates_[c].known == index) candidate = &candidates_[c];
    }
    if (candidate == nullptr) {
      if (candidateCount_ >= kMaxKnown) continue;
      candidate = &candidates_[candidateCount_++];
      candidate->known = index;
      candidate->rssi = INT32_MIN;
    }
    if (rssi <= candidate->rssi) continue;
    candidate->rssi = rssi;
    candidate->auth = static_cast<uint8_t>(WiFi.encryptionType(i));
    copyAccessPoint(candidate->bssid, candidate->channel, i);
  }
  for (uint8_t i = 1; i < candidateCount_; ++i) {
    for (uint8_t j = i; j > 0 && candidates_[j].rssi > candidates_[j - 1].rssi; --j) {
      const Candidate swap = candidates_[j];
      candidates_[j] = candidates_[j - 1];
      candidates_[j - 1] = swap;
    }
  }
  visibleCandidates_ = candidateCount_;
  scanCompletedAt_ = millis();
  WiFi.scanDelete();

  diag_.savedSeen = visibleCandidates_ > 0;
  if (diag_.savedSeen) {
    const Candidate& best = candidates_[0];
    diag_.savedSsid = known_[best.known].ssid;
    diag_.savedRssi = best.rssi;
    diag_.savedChannel = best.channel;
    diag_.savedAuth = best.auth;
    Serial.printf("Wi-Fi: rede salva \"%s\" na busca: %ld dBm, canal %ld, %s\n", diag_.savedSsid,
                  static_cast<long>(best.rssi), static_cast<long>(best.channel), wifi::authLabel(best.auth));
  }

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
    candidate.rssi = 0;
    candidate.auth = wifi::kWpa2Psk;
  }
}

bool WiFiService::beginBestCandidate() {
  if (candidateNext_ >= candidateCount_) {
    return false;
  }
  currentCandidate_ = candidateNext_;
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
    // The driver checks only that channel for that access point.
    WiFi.setScanMethod(WIFI_FAST_SCAN);
    WiFi.begin(entry.ssid, password, candidate.channel, candidate.bssid, false);
  } else {
    // Every channel, then the strongest access point with that name.
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.begin(entry.ssid, password, 0, nullptr, false);
  }
  state_ = State::kConnecting;
  startConnect(true);
  return true;
}

bool WiFiService::startConnect(bool fresh) {
  // WPA3 routers (also in WPA2/WPA3 mode) may require the "hash-to-element"
  // SAE method; the driver's default only offers the older one.
  wifi_config_t conf;
  if (esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.sae_pwe_h2e != WPA3_SAE_PWE_BOTH) {
    conf.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    esp_wifi_set_config(WIFI_IF_STA, &conf);
  }
  if (!fresh) esp_wifi_disconnect();
  esp_err_t err = esp_wifi_connect();
  if (err == ESP_ERR_WIFI_STATE) {
    // A scan is still running (one we gave up on): stop it and try again.
    esp_wifi_scan_stop();
    err = esp_wifi_connect();
  }
  if (err != ESP_OK) {
    diag_.driverError = err;
    diag_.driverStep = "conexão";
    Serial.printf("Wi-Fi: o driver recusou a conexão (%s)\n", esp_err_to_name(err));
    logLine("o driver recusou a conexão: %s", esp_err_to_name(err));
    // No event follows a refusal: the attempt retries after its quiet time.
    if (state_ == State::kConnecting) attempt_.refused(millis());
    return false;
  }
  return true;
}

void WiFiService::roundFailed() {
  if (failedRounds_ < 255) ++failedRounds_;
  backoffMs_ = backoffMs_ == 0 ? kBackoffMinMs : min(backoffMs_ * 2, kBackoffMaxMs);
  logLine("nenhuma rede salva conectou; nova tentativa em %lu s", static_cast<unsigned long>(backoffMs_ / 1000));
  enterIdle(backoffMs_);
}

void WiFiService::readEvents() {
  for (;;) {
    DriverEventSlot event;
    portENTER_CRITICAL(&eventMux);
    if (eventsRead_ == eventsWritten) {
      portEXIT_CRITICAL(&eventMux);
      return;
    }
    if (eventsWritten - eventsRead_ > kEventSlots) eventsRead_ = eventsWritten - kEventSlots;  // overrun
    event = eventRing[eventsRead_ % kEventSlots];
    ++eventsRead_;
    portEXIT_CRITICAL(&eventMux);

    if (event.type == kEventScanDone) {
      // A scan we stopped earlier may report in after a new one started.
      if (state_ == State::kScanning && static_cast<int32_t>(event.ms - stateSince_) >= 0) {
        scanDone_ = true;
        diag_.scanDriverFailed = event.reason != 0;
      }
      continue;
    }
    if (event.type == kEventJoined) {
      Serial.println("Wi-Fi: associado ao roteador; aguardando a senha e o IP");
      if (state_ == State::kConnecting) attempt_.joined(event.ms);
      continue;
    }
    if (!wifi::voluntary(event.reason)) lastReason_ = event.reason;
    Serial.printf("Wi-Fi: desconectado, motivo %u (%s)\n", event.reason, wifi::reasonLabel(event.reason));
    if (state_ == State::kConnecting) attempt_.drop(event.reason, event.ms);
  }
}

void WiFiService::attemptFailed() {
  const uint8_t reason = attempt_.reason();
  const bool noAddress = reason == 0 && attempt_.everJoined();
  const char* why = noAddress ? "entrou na rede mas não recebeu IP (DHCP)"
                    : reason != 0 ? wifi::reasonLabel(reason)
                                  : "tempo esgotado";
  char codes[40];
  uint8_t trail[wifi::Attempt::kTrailMax];
  for (uint8_t i = 0; i < attempt_.trailCount(); ++i) trail[i] = attempt_.trail(i);
  formatCodes(trail, attempt_.trailCount(), codes, sizeof(codes));
  Serial.printf("Wi-Fi: falha ao conectar a \"%s\" após %u tentativa(s): %s (códigos %s)\n", currentSsid_,
                attempt_.tries(), why, codes[0] != '\0' ? codes : "nenhum");
  // The candidate's scan details, unless a scan since then rebuilt the list
  // (reconnection after a drop).
  const Candidate& candidate = candidates_[currentCandidate_];
  const bool current =
      currentCandidate_ < candidateCount_ && strcmp(known_[candidate.known].ssid, currentSsid_) == 0;
  if (current && candidate.channel > 0) {
    logLine("falha (%ld dBm, canal %ld, %s) após %u tentativa(s): %s; códigos %s", static_cast<long>(candidate.rssi),
            static_cast<long>(candidate.channel), wifi::authLabel(candidate.auth), attempt_.tries(), why,
            codes[0] != '\0' ? codes : "nenhum");
  } else if (current) {
    logLine("falha (rede fora da busca) após %u tentativa(s): %s; códigos %s", attempt_.tries(), why,
            codes[0] != '\0' ? codes : "nenhum");
  } else {
    logLine("falha após %u tentativa(s): %s; códigos %s", attempt_.tries(), why, codes[0] != '\0' ? codes : "nenhum");
  }

  if (diag_.failedAttempts < 0xFFFF) ++diag_.failedAttempts;
  diag_.failing = true;
  diag_.tries = attempt_.tries();
  diag_.joined = attempt_.everJoined();
  diag_.reason = reason;
  diag_.codeCount = attempt_.trailCount();
  memcpy(diag_.codes, trail, diag_.codeCount);

  WiFi.disconnect();
  currentSsid_[0] = '\0';
  if (!beginBestCandidate()) {
    roundFailed();
  }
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
  readEvents();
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
      // Results are ours once the driver said the scan is over; the core
      // has stored them by then (wifi::scanStep waits up to our limit).
      const int16_t found = scanDone_ ? WiFi.scanComplete() : static_cast<int16_t>(WIFI_SCAN_RUNNING);
      if (wifi::scanStep(found, scanStartFailed_, now - stateSince_) == wifi::ScanStep::kWait) {
        break;
      }
      diag_.scanned = true;
      diag_.scanFinished = found >= 0;
      diag_.scanFound = found > 0 ? found : 0;
      diag_.scanMs = now - stateSince_;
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
      if (visibleCandidates_ == 0 && found >= 0) {
        logLine("busca: %d rede(s), nenhuma salva à vista (2,4 GHz?); tentando pelo nome",
                static_cast<int>(found));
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
        diag_.failing = false;
        diag_.driverError = 0;
        state_ = State::kConnected;
        stateSince_ = now;
        Serial.printf("Wi-Fi: conectado a \"%s\" na tentativa %u, IP %s, %ld dBm, canal %ld\n", currentSsid_,
                      attempt_.tries(), WiFi.localIP().toString().c_str(), static_cast<long>(WiFi.RSSI()),
                      static_cast<long>(WiFi.channel()));
        logLine("conectado na tentativa %u · %ld dBm · canal %ld", attempt_.tries(),
                static_cast<long>(WiFi.RSSI()), static_cast<long>(WiFi.channel()));
        break;
      }
      if (attempt_.retryDue(now)) {
        // Same router, same settings: many turn the first association down.
        Serial.printf("Wi-Fi: tentativa %u de %u\n", attempt_.tries(), wifi::kMaxTries);
        startConnect(false);
      } else if (attempt_.failed(now)) {
        attemptFailed();
      }
      break;
    }

    case State::kConnected:
      if (WiFi.status() != WL_CONNECTED) {
        ++drops_;
        const uint32_t minutes = (now - stateSince_) / 60000;
        Serial.printf("Wi-Fi: conexao com \"%s\" perdida (%s); reconectando\n", currentSsid_,
                      wifi::reasonLabel(lastReason_));
        logLine("conexão perdida depois de %lu min: %s", static_cast<unsigned long>(minutes),
                wifi::reasonLabel(lastReason_));
        // Straight back to the same router (drops are often brief); a full
        // scan only if that attempt fails.
        candidateNext_ = candidateCount_;
        stateSince_ = now;
        attempt_.start(now);
        state_ = State::kConnecting;
        startConnect(false);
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

WiFiService::Diag WiFiService::diag() const {
  Diag d = diag_;
  if (state_ == State::kConnecting) {
    d.tries = attempt_.tries();
    d.joinedNow = attempt_.isJoined();
  }
  if (state_ == State::kIdle) {
    const int32_t left = static_cast<int32_t>(idleUntil_ - millis());
    d.retryInMs = left > 0 ? static_cast<uint32_t>(left) : 0;
  }
  return d;
}

wifi::Advice WiFiService::advice() const {
  if (connected() || knownCount_ == 0) return {{"", "", ""}};
  wifi::Findings f;
  f.scanFinished = diag_.scanned && diag_.scanFinished;
  f.savedSeen = diag_.savedSeen;
  f.rssi = diag_.savedRssi;
  f.auth = diag_.savedAuth;
  f.attempted = diag_.failing;
  f.joined = diag_.joined;
  f.reason = diag_.reason;
  return wifi::advise(f);
}

size_t WiFiService::formatDiag(char* out, size_t capacity, bool withName) const {
  if (capacity == 0) return 0;
  size_t used = 0;
  out[0] = '\0';
  const Diag d = diag();
  char line[160];
  auto append = [&](const char* text) {
    const size_t length = strlen(text);
    if (used + length >= capacity) return;
    memcpy(out + used, text, length + 1);
    used += length;
  };

  if (connected()) {
    snprintf(line, sizeof(line), "Wi-Fi: conectado · %ld dBm · canal %ld\n", static_cast<long>(WiFi.RSSI()),
             static_cast<long>(WiFi.channel()));
  } else if (state_ == State::kConnecting) {
    snprintf(line, sizeof(line), "Wi-Fi: conectando · tentativa %u de %u%s\n", d.tries, wifi::kMaxTries,
             d.joinedNow ? " · associado, aguardando IP" : "");
  } else if (state_ == State::kIdle) {
    snprintf(line, sizeof(line), "Wi-Fi: aguardando · nova rodada em %lu s\n",
             static_cast<unsigned long>((d.retryInMs + 999) / 1000));
  } else {
    snprintf(line, sizeof(line), "Wi-Fi: %s · %u rede(s) salva(s)\n", stateLabel(), knownCount_);
  }
  append(line);

  if (!d.scanned) {
    append("Busca: nenhuma ainda\n");
  } else if (d.scanFinished) {
    snprintf(line, sizeof(line), "Busca: %d rede(s) em %lu,%lu s\n", static_cast<int>(d.scanFound),
             static_cast<unsigned long>(d.scanMs / 1000), static_cast<unsigned long>(d.scanMs % 1000 / 100));
    append(line);
  } else {
    snprintf(line, sizeof(line), "Busca: não terminou em %lu s\n", static_cast<unsigned long>(d.scanMs / 1000));
    append(line);
  }
  if (d.scanDriverFailed) append("Busca: o driver informou falha\n");
  if (d.driverError != 0) {
    snprintf(line, sizeof(line), "Driver recusou %s: %s\n", d.driverStep,
             esp_err_to_name(static_cast<esp_err_t>(d.driverError)));
    append(line);
  }

  if (d.scanned && knownCount_ > 0) {
    if (d.savedSeen) {
      if (withName) {
        snprintf(line, sizeof(line), "Rede salva \"%s\": %ld dBm · canal %ld · %s%s\n", d.savedSsid,
                 static_cast<long>(d.savedRssi), static_cast<long>(d.savedChannel), wifi::authLabel(d.savedAuth),
                 wifi::authSupported(d.savedAuth) ? "" : " (não suportada)");
      } else {
        snprintf(line, sizeof(line), "Rede salva na busca: %ld dBm · canal %ld · %s%s\n",
                 static_cast<long>(d.savedRssi), static_cast<long>(d.savedChannel), wifi::authLabel(d.savedAuth),
                 wifi::authSupported(d.savedAuth) ? "" : " (não suportada)");
      }
      append(line);
    } else if (d.scanFinished) {
      append("Rede salva: não apareceu na busca\n");
    }
  }

  if (d.failedAttempts > 0) {
    char codes[40];
    formatCodes(d.codes, d.codeCount, codes, sizeof(codes));
    const char* why = d.reason != 0 ? wifi::reasonLabel(d.reason)
                      : d.joined    ? "entrou na rede mas não recebeu IP (DHCP)"
                                    : "tempo esgotado";
    snprintf(line, sizeof(line), "Falhas: %u · última após %u tentativa(s): %s · códigos %s\n", d.failedAttempts,
             d.tries, why, codes[0] != '\0' ? codes : "nenhum");
    append(line);
  }

  snprintf(line, sizeof(line), "Memória interna: %u KB livres · maior bloco %u KB\n",
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
           static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
  append(line);

  const wifi::Advice tip = advice();
  if (tip.lines[0][0] != '\0') {
    snprintf(line, sizeof(line), "Dica: %s%s%s%s%s\n", tip.lines[0], tip.lines[1][0] != '\0' ? " " : "",
             tip.lines[1], tip.lines[2][0] != '\0' ? " " : "", tip.lines[2]);
    append(line);
  }
  return used;
}

