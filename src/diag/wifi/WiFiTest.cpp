// Wi-Fi test image (PlatformIO env "wifi_test", built only there).
//
// Only the radio, the screen and the serial port: no apps, no AI, no card.
// It answers, on the board itself, the questions the T-Embed AI image could
// not settle from a distance:
//   1. Does the core's own scan (Arduino-ESP32 2.0.17, the way rc.6 and
//      earlier scanned) finish, and how long does it take?
//   2. Does a scan with every setting filled in (what rc.7 does) finish
//      faster, and does it see the saved network (signal, channel, security)?
//   3. Does the board join the saved network the way most firmwares do
//      (WiFi.begin with the core's defaults and its automatic reconnect)?
//      If not, with the rc.7 settings?  If not, with the transmit power
//      lowered to 8.5 dBm (a known fix for some ESP32-S3 boards)?
//   4. Once joined: address, DNS, plain HTTP (connectivity check) and HTTPS
//      to api.anthropic.com with the firmware's own certificate bundle (a
//      401 answer is expected: no key is sent).
//
// The saved networks are read from the T-Embed AI settings (NVS namespace
// "tembed-wifi", read-only; the Web Flasher keeps them unless "Instalação
// limpa" is checked).  A network can also be given over the serial port,
// for this run only: wifi add "nome" "senha".  The password is never
// printed, only its length.
//
// Serial port 115200: a line per step, then "TESTE DE WI-FI: FIM" and a
// summary that repeats every 20 s.  "teste" (serial) or the encoder button
// runs it again.  LEDs: blue while testing, green with internet, yellow
// joined without internet, red when it did not join.
#include <Arduino.h>
#include <FastLED.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_arduino_version.h>
#include <esp_heap_caps.h>
#include <esp_wifi.h>

#include "BoardPins.h"
#include "services/WiFiLogic.h"

extern const uint8_t kRootCaBundle[] asm("_binary_data_cert_x509_crt_bundle_bin_start");

int tftSpiHz = 40000000;  // panel clock (TftSetup.h)

namespace {
TFT_eSPI tft;
CRGB leds[pins::kRgbCount];

constexpr uint8_t kMaxNetworks = 5;
constexpr uint32_t kScanLimitMs = 20000;
constexpr uint32_t kJoinLimitMs = 20000;
constexpr uint32_t kSummaryEveryMs = 20000;

struct Network {
  char ssid[33];
  char password[65];
};

Network saved[kMaxNetworks];
uint8_t savedCount = 0;
Network typed;  // from "wifi add" on the serial port, this run only
bool hasTyped = false;

// ---------------------------------------------------------------------------
// Driver events, written by the Wi-Fi event task, read by the test.
enum : uint8_t { kEvScanDone, kEvJoined, kEvDrop, kEvGotIp };
struct EventSlot {
  uint8_t type;
  uint8_t value;  // scan: status (0 ok); drop: reason
  uint32_t ms;
};
constexpr uint32_t kSlots = 16;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
EventSlot ring[kSlots];
volatile uint32_t written = 0;
uint32_t readCount = 0;

void push(uint8_t type, uint8_t value) {
  const uint32_t now = millis();
  portENTER_CRITICAL(&mux);
  EventSlot& slot = ring[written % kSlots];
  slot.type = type;
  slot.value = value;
  slot.ms = now;
  written = written + 1;
  portEXIT_CRITICAL(&mux);
}

bool nextEvent(EventSlot& out) {
  portENTER_CRITICAL(&mux);
  if (readCount == written) {
    portEXIT_CRITICAL(&mux);
    return false;
  }
  if (written - readCount > kSlots) readCount = written - kSlots;
  out = ring[readCount % kSlots];
  ++readCount;
  portEXIT_CRITICAL(&mux);
  return true;
}

void onEvent(arduino_event_t* event) {
  if (event == nullptr) return;
  switch (event->event_id) {
    case ARDUINO_EVENT_WIFI_SCAN_DONE:
      push(kEvScanDone, event->event_info.wifi_scan_done.status == 0 ? 0 : 1);
      break;
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
      push(kEvJoined, 0);
      break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      push(kEvDrop, event->event_info.wifi_sta_disconnected.reason);
      break;
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      push(kEvGotIp, 0);
      break;
    default:
      break;
  }
}

// ---------------------------------------------------------------------------
// Results.
struct ScanResult {
  bool done{false};
  bool driverFailed{false};
  int16_t found{-1};
  uint32_t ms{0};
  esp_err_t startError{ESP_OK};
};

struct Sighting {
  bool seen{false};
  int32_t rssi{0};
  int32_t channel{0};
  uint8_t auth{0};
  uint8_t bssid[6]{};
  uint8_t accessPoints{0};  // with that name
};

struct JoinResult {
  bool tried{false};
  bool gotIp{false};
  bool joined{false};
  uint32_t ms{0};
  uint8_t reasons[8]{};
  uint8_t reasonCount{0};
  esp_err_t driverError{ESP_OK};
};

struct NetResult {
  bool dnsOk{false};
  uint32_t dnsMs{0};
  int httpStatus{0};
  bool tlsOk{false};
  uint32_t tlsMs{0};
  int tlsStatus{0};
};

ScanResult scanCore;
ScanResult scanFixed;
Sighting sighting;
const char* kVariantNames[] = {"padrão do núcleo", "ajustes da rc.7", "potência reduzida"};
const char* kVariantShort[] = {"padrao", "rc.7", "pot. baixa"};
constexpr uint8_t kVariants = 3;
JoinResult joins[kVariants];
int8_t joinedWith = -1;
NetResult net;
const Network* target = nullptr;
uint8_t channelCount[15];
uint32_t lastSummary = 0;
bool finished = false;

// ---------------------------------------------------------------------------
// Output.
void ledAll(const CRGB& colour) {
  fill_solid(leds, pins::kRgbCount, colour);
  FastLED.show();
}

void tenths(char* out, size_t n, uint32_t ms) {
  snprintf(out, n, "%lu,%lu s", static_cast<unsigned long>(ms / 1000), static_cast<unsigned long>(ms % 1000 / 100));
}

// The screen fonts are ASCII only: no accents there.
void screenStatus(const char* line) {
  tft.fillRect(0, 150, tft.width(), 20, TFT_BLACK);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString(line, 6, 152, 2);
}

void printEvent(const EventSlot& event, uint32_t since) {
  const unsigned long at = static_cast<unsigned long>(event.ms - since);
  switch (event.type) {
    case kEvScanDone:
      Serial.printf("  [%5lu ms] busca terminou%s\n", at, event.value == 0 ? "" : " (o driver informou falha)");
      break;
    case kEvJoined:
      Serial.printf("  [%5lu ms] associado ao roteador\n", at);
      break;
    case kEvDrop:
      Serial.printf("  [%5lu ms] desconectado: motivo %u (%s)\n", at, event.value, wifi::reasonLabel(event.value));
      break;
    case kEvGotIp:
      Serial.printf("  [%5lu ms] recebeu IP\n", at);
      break;
  }
}

void drainEvents(uint32_t since) {
  EventSlot event;
  while (nextEvent(event)) printEvent(event, since);
}

// ---------------------------------------------------------------------------
// Steps.
void loadSaved() {
  savedCount = 0;
  Preferences prefs;
  if (!prefs.begin("tembed-wifi", true)) return;  // namespace absent: nothing saved
  const uint8_t count = min<uint8_t>(prefs.getUChar("count", 0), kMaxNetworks);
  for (uint8_t i = 0; i < count; ++i) {
    char key[4];
    snprintf(key, sizeof(key), "s%u", i);
    const String ssid = prefs.getString(key, "");
    snprintf(key, sizeof(key), "p%u", i);
    const String password = prefs.getString(key, "");
    if (ssid.length() == 0 || ssid.length() > 32 || password.length() > 64) continue;
    strncpy(saved[savedCount].ssid, ssid.c_str(), sizeof(saved[savedCount].ssid) - 1);
    saved[savedCount].ssid[32] = '\0';
    strncpy(saved[savedCount].password, password.c_str(), sizeof(saved[savedCount].password) - 1);
    saved[savedCount].password[64] = '\0';
    ++savedCount;
  }
  prefs.end();
}

void describePassword(const Network& network) {
  const size_t length = strlen(network.password);
  const bool spaces = length > 0 && (network.password[0] == ' ' || network.password[length - 1] == ' ');
  if (length == 0) {
    Serial.println("  senha: vazia (rede aberta)");
  } else {
    Serial.printf("  senha: %u caractere(s)%s\n", static_cast<unsigned>(length),
                  spaces ? ", com ESPAÇO no começo ou no fim (confira)" : "");
  }
}

bool waitScanDone(ScanResult& result, uint32_t started, uint32_t limitMs) {
  EventSlot event;
  while (millis() - started < limitMs) {
    while (nextEvent(event)) {
      if (event.type == kEvScanDone) {
        result.driverFailed = event.value != 0;
        return true;
      }
      printEvent(event, started);
    }
    delay(10);
  }
  return false;
}

// 1. The core's synchronous scan, as rc.6 and earlier started it (async
//    there; the same request either way).
void runCoreScan() {
  Serial.println("\n1) Busca do núcleo (Arduino-ESP32 2.0.17, como até a rc.6)");
  screenStatus("1/4 Busca do nucleo...");
  WiFi.scanDelete();
  drainEvents(millis());
  const uint32_t started = millis();
  scanCore.found = WiFi.scanNetworks(false, false);
  scanCore.ms = millis() - started;
  scanCore.done = scanCore.found >= 0;
  char took[16];
  tenths(took, sizeof(took), scanCore.ms);
  if (scanCore.done) {
    Serial.printf("  %d rede(s) em %s\n", static_cast<int>(scanCore.found), took);
  } else {
    Serial.printf("  não terminou: o núcleo desistiu após %s (código %d)\n", took, static_cast<int>(scanCore.found));
    esp_wifi_scan_stop();
  }
  // Let the driver's own "done" (or the stop) arrive before the next scan.
  ScanResult ignored;
  waitScanDone(ignored, millis(), 3000);
  WiFi.scanDelete();
}

// 2. Every field of the request set (rc.7).
void runFixedScan() {
  Serial.println("\n2) Busca com todos os campos preenchidos (rc.7)");
  screenStatus("2/4 Busca corrigida...");
  WiFi.scanDelete();
  wifi_scan_config_t config;
  memset(&config, 0, sizeof(config));
  config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
  config.scan_time.active.min = 100;
  config.scan_time.active.max = 300;
  config.scan_time.passive = 360;
  const uint32_t started = millis();
  scanFixed.startError = esp_wifi_scan_start(&config, false);
  if (scanFixed.startError != ESP_OK) {
    Serial.printf("  o driver recusou a busca: %s\n", esp_err_to_name(scanFixed.startError));
    return;
  }
  scanFixed.done = waitScanDone(scanFixed, started, kScanLimitMs);
  scanFixed.ms = millis() - started;
  char took[16];
  tenths(took, sizeof(took), scanFixed.ms);
  if (!scanFixed.done) {
    Serial.printf("  não terminou em %s\n", took);
    esp_wifi_scan_stop();
    return;
  }
  delay(20);  // the core stores the results in the same event, just before us
  scanFixed.found = WiFi.scanComplete();
  if (scanFixed.found < 0) {
    Serial.printf("  terminou em %s, mas o núcleo não entregou a lista (%d)\n", took,
                  static_cast<int>(scanFixed.found));
    scanFixed.done = false;
    return;
  }
  Serial.printf("  %d rede(s) em %s%s\n", static_cast<int>(scanFixed.found), took,
                scanFixed.driverFailed ? " (o driver informou falha)" : "");

  memset(channelCount, 0, sizeof(channelCount));
  uint8_t unsupported = 0;
  for (int16_t i = 0; i < scanFixed.found; ++i) {
    const int32_t channel = WiFi.channel(static_cast<uint8_t>(i));
    if (channel > 0 && channel < 15) ++channelCount[channel];
    if (!wifi::authSupported(WiFi.encryptionType(static_cast<uint8_t>(i)))) ++unsupported;
  }
  Serial.print("  redes por canal:");
  for (uint8_t c = 1; c < 15; ++c) {
    if (channelCount[c] > 0) Serial.printf(" c%u=%u", c, channelCount[c]);
  }
  Serial.printf("\n  redes com segurança que o T-Embed não usa (WEP, Enterprise): %u\n", unsupported);
}

void pickTarget() {
  target = nullptr;
  sighting = Sighting();
  const Network* candidates[kMaxNetworks + 1];
  uint8_t count = 0;
  if (hasTyped) candidates[count++] = &typed;
  for (uint8_t i = 0; i < savedCount; ++i) candidates[count++] = &saved[i];
  if (count == 0) return;

  Serial.println("\n   Redes salvas:");
  for (uint8_t k = 0; k < count; ++k) {
    Sighting best;
    for (int16_t i = 0; i < scanFixed.found; ++i) {
      if (WiFi.SSID(static_cast<uint8_t>(i)) != candidates[k]->ssid) continue;
      ++best.accessPoints;
      if (best.seen && WiFi.RSSI(static_cast<uint8_t>(i)) <= best.rssi) continue;
      best.seen = true;
      best.rssi = WiFi.RSSI(static_cast<uint8_t>(i));
      best.channel = WiFi.channel(static_cast<uint8_t>(i));
      best.auth = WiFi.encryptionType(static_cast<uint8_t>(i));
      const uint8_t* bssid = WiFi.BSSID(static_cast<uint8_t>(i));
      if (bssid != nullptr) memcpy(best.bssid, bssid, 6);
    }
    if (best.seen) {
      Serial.printf("  \"%s\": %ld dBm, canal %ld, %s%s, %u ponto(s) de acesso com esse nome\n", candidates[k]->ssid,
                    static_cast<long>(best.rssi), static_cast<long>(best.channel), wifi::authLabel(best.auth),
                    wifi::authSupported(best.auth) ? "" : " (NÃO SUPORTADA)", best.accessPoints);
    } else {
      Serial.printf("  \"%s\": não apareceu na busca (5 GHz? desligada? longe?)\n", candidates[k]->ssid);
    }
    describePassword(*candidates[k]);
    // The first one the scan saw is the one to test; else the first one.
    if (target == nullptr || (best.seen && !sighting.seen)) {
      target = candidates[k];
      sighting = best;
    }
  }
}

void setPweBoth() {
  wifi_config_t conf;
  if (esp_wifi_get_config(WIFI_IF_STA, &conf) != ESP_OK) return;
  conf.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
  esp_wifi_set_config(WIFI_IF_STA, &conf);
}

// 3. One way of joining; true with an IP address.
bool tryJoin(uint8_t variant) {
  JoinResult& r = joins[variant];
  r = JoinResult();
  r.tried = true;
  Serial.printf("\n3.%u) Conexão: %s\n", variant + 1, kVariantNames[variant]);
  char status[40];
  snprintf(status, sizeof(status), "3/4 Conectando (%s)...", kVariantShort[variant]);
  screenStatus(status);

  WiFi.disconnect();
  delay(400);
  drainEvents(millis());

  const uint32_t started = millis();
  if (variant == 0) {
    // What most firmwares do: the core's defaults, its own reconnects.
    WiFi.setMinSecurity(WIFI_AUTH_WPA2_PSK);
    WiFi.setScanMethod(WIFI_FAST_SCAN);
    WiFi.setAutoReconnect(true);
    WiFi.begin(target->ssid, target->password);
  } else {
    WiFi.setAutoReconnect(false);
    WiFi.setMinSecurity(WIFI_AUTH_WPA_PSK);
    if (variant == 2) {
      WiFi.setTxPower(WIFI_POWER_8_5dBm);
      Serial.println("  potência de transmissão: 8,5 dBm");
    }
    if (sighting.seen) {
      WiFi.setScanMethod(WIFI_FAST_SCAN);
      WiFi.begin(target->ssid, target->password, sighting.channel, sighting.bssid, false);
    } else {
      WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
      WiFi.begin(target->ssid, target->password, 0, nullptr, false);
    }
    setPweBoth();
    r.driverError = esp_wifi_connect();
    if (r.driverError != ESP_OK) Serial.printf("  o driver recusou: %s\n", esp_err_to_name(r.driverError));
  }

  uint32_t retryAt = 0;
  uint8_t tries = 1;
  EventSlot event;
  while (millis() - started < kJoinLimitMs) {
    while (nextEvent(event)) {
      printEvent(event, started);
      if (event.type == kEvJoined) r.joined = true;
      if (event.type == kEvDrop && !wifi::voluntary(event.value)) {
        if (r.reasonCount < sizeof(r.reasons)) r.reasons[r.reasonCount++] = event.value;
        if (variant != 0 && tries < 4) retryAt = millis() + 1500;
      }
      if (event.type == kEvGotIp) {
        r.gotIp = true;
        r.ms = millis() - started;
        char took[16];
        tenths(took, sizeof(took), r.ms);
        Serial.printf("  CONECTOU em %s\n", took);
        return true;
      }
    }
    if (retryAt != 0 && static_cast<int32_t>(millis() - retryAt) >= 0) {
      retryAt = 0;
      ++tries;
      Serial.printf("  nova tentativa (%u de 4)\n", tries);
      esp_wifi_disconnect();
      const esp_err_t err = esp_wifi_connect();
      if (err != ESP_OK) {
        r.driverError = err;
        Serial.printf("  o driver recusou: %s\n", esp_err_to_name(err));
      }
    }
    delay(10);
  }
  r.ms = millis() - started;
  Serial.printf("  não recebeu IP em %lu s%s\n", static_cast<unsigned long>(kJoinLimitMs / 1000),
                r.joined ? " (chegou a associar: senha, WPA3 ou DHCP)" : "");
  WiFi.setAutoReconnect(false);
  return false;
}

int readStatusLine(Client& client, uint32_t timeoutMs) {
  const uint32_t started = millis();
  char line[64];
  size_t used = 0;
  while (millis() - started < timeoutMs) {
    while (client.available() > 0) {
      const int c = client.read();
      if (c == '\n' || used + 1 >= sizeof(line)) {
        line[used] = '\0';
        int code = 0;
        if (sscanf(line, "HTTP/%*s %d", &code) == 1) return code;
        return -1;
      }
      if (c != '\r') line[used++] = static_cast<char>(c);
    }
    if (!client.connected()) break;
    delay(5);
  }
  return 0;
}

// 4. The path the AI requests take.
void runNetworkTests() {
  Serial.println("\n4) Internet");
  screenStatus("4/4 Testando internet...");
  Serial.printf("  IP %s, roteador %s, DNS %s\n", WiFi.localIP().toString().c_str(),
                WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP(0).toString().c_str());
  Serial.printf("  sinal %ld dBm, canal %ld\n", static_cast<long>(WiFi.RSSI()), static_cast<long>(WiFi.channel()));

  IPAddress address;
  uint32_t started = millis();
  net.dnsOk = WiFi.hostByName("api.anthropic.com", address) == 1;
  net.dnsMs = millis() - started;
  Serial.printf("  DNS api.anthropic.com: %s (%lu ms)\n", net.dnsOk ? address.toString().c_str() : "FALHOU",
                static_cast<unsigned long>(net.dnsMs));

  WiFiClient plain;
  plain.setTimeout(5);
  if (plain.connect("connectivitycheck.gstatic.com", 80)) {
    plain.print("GET /generate_204 HTTP/1.1\r\nHost: connectivitycheck.gstatic.com\r\nConnection: close\r\n\r\n");
    net.httpStatus = readStatusLine(plain, 6000);
  } else {
    net.httpStatus = -2;
  }
  plain.stop();
  Serial.printf("  HTTP (teste de conectividade do Google): %s %d\n", net.httpStatus == 204 ? "OK," : "FALHOU, resposta",
                net.httpStatus);

  WiFiClientSecure tls;
  tls.setCACertBundle(kRootCaBundle);
  tls.setHandshakeTimeout(20);
  tls.setTimeout(15);
  started = millis();
  net.tlsOk = tls.connect("api.anthropic.com", 443) == 1;
  net.tlsMs = millis() - started;
  if (net.tlsOk) {
    tls.print("GET /v1/models HTTP/1.1\r\nHost: api.anthropic.com\r\nanthropic-version: 2023-06-01\r\n"
              "Connection: close\r\n\r\n");
    net.tlsStatus = readStatusLine(tls, 10000);
    Serial.printf("  HTTPS api.anthropic.com: certificado OK em %lu ms, resposta %d%s\n",
                  static_cast<unsigned long>(net.tlsMs), net.tlsStatus,
                  net.tlsStatus == 401 ? " (esperado: o teste não manda chave)" : "");
  } else {
    char error[100] = "";
    tls.lastError(error, sizeof(error));
    Serial.printf("  HTTPS api.anthropic.com: FALHOU após %lu ms (%s)\n", static_cast<unsigned long>(net.tlsMs), error);
  }
  tls.stop();
  Serial.printf("  memória interna livre: %u KB\n",
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}

// ---------------------------------------------------------------------------
// Summary, on the screen and the serial port.
void scanText(char* out, size_t n, const ScanResult& scan) {
  char took[16];
  tenths(took, sizeof(took), scan.ms);
  if (scan.startError != ESP_OK) {
    snprintf(out, n, "recusada");
  } else if (!scan.done) {
    snprintf(out, n, "nao terminou (%s)", took);
  } else {
    snprintf(out, n, "%d redes em %s", static_cast<int>(scan.found), took);
  }
}

void joinText(char* out, size_t n) {
  if (target == nullptr) {
    snprintf(out, n, "nenhuma rede salva");
    return;
  }
  if (joinedWith >= 0) {
    char took[16];
    tenths(took, sizeof(took), joins[joinedWith].ms);
    snprintf(out, n, "OK (%s) em %s", kVariantShort[joinedWith], took);
    return;
  }
  size_t used = static_cast<size_t>(snprintf(out, n, "FALHOU"));
  uint8_t shown = 0;
  for (uint8_t v = 0; v < kVariants && used + 1 < n; ++v) {
    for (uint8_t i = 0; i < joins[v].reasonCount && shown < 6 && used + 1 < n; ++i, ++shown) {
      const int w = snprintf(out + used, n - used, shown == 0 ? " - %u" : ",%u", joins[v].reasons[i]);
      if (w < 0) break;
      used += static_cast<size_t>(w);
    }
  }
}

void netText(char* out, size_t n) {
  if (joinedWith < 0) {
    snprintf(out, n, "-");
  } else if (net.tlsOk) {
    snprintf(out, n, "OK - HTTPS OK (%d)", net.tlsStatus);
  } else {
    snprintf(out, n, "%s - HTTPS falhou", net.httpStatus == 204 ? "HTTP OK" : net.dnsOk ? "sem HTTP" : "sem DNS");
  }
}

void printSummary() {
  char a[48], b[48], j[64], i[48];
  scanText(a, sizeof(a), scanCore);
  scanText(b, sizeof(b), scanFixed);
  joinText(j, sizeof(j));
  netText(i, sizeof(i));
  Serial.printf("\n=== Resumo do teste de Wi-Fi (v%s) ===\n", T_EMBED_AI_VERSION);
  Serial.printf("Busca do núcleo:   %s\n", a);
  Serial.printf("Busca corrigida:   %s\n", b);
  if (target != nullptr) {
    if (sighting.seen) {
      Serial.printf("Rede \"%s\": %ld dBm, canal %ld, %s\n", target->ssid, static_cast<long>(sighting.rssi),
                    static_cast<long>(sighting.channel), wifi::authLabel(sighting.auth));
    } else {
      Serial.printf("Rede \"%s\": não apareceu na busca\n", target->ssid);
    }
  }
  for (uint8_t v = 0; v < kVariants; ++v) {
    if (!joins[v].tried) continue;
    Serial.printf("Conexão (%s): %s", kVariantNames[v], joins[v].gotIp ? "OK" : "falhou");
    if (joins[v].reasonCount > 0) {
      Serial.print(" · motivos");
      for (uint8_t k = 0; k < joins[v].reasonCount; ++k) Serial.printf(" %u", joins[v].reasons[k]);
    }
    if (joins[v].driverError != ESP_OK) Serial.printf(" · driver: %s", esp_err_to_name(joins[v].driverError));
    Serial.println();
  }
  Serial.printf("Internet:          %s\n", i);
  Serial.println("Copie estas linhas para o suporte. \"teste\" roda de novo.");
}

void drawSummary() {
  char a[48], b[48], j[64], i[48], line[64];
  scanText(a, sizeof(a), scanCore);
  scanText(b, sizeof(b), scanFixed);
  joinText(j, sizeof(j));
  netText(i, sizeof(i));
  const bool internet = joinedWith >= 0 && (net.tlsOk || net.httpStatus == 204);
  const uint16_t accent = internet ? TFT_GREEN : joinedWith >= 0 ? TFT_YELLOW : TFT_RED;

  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(accent, TFT_BLACK);
  tft.drawString("Teste de Wi-Fi", 6, 4, 4);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  snprintf(line, sizeof(line), "Busca nucleo: %s", a);
  tft.drawString(line, 6, 36, 2);
  snprintf(line, sizeof(line), "Busca rc.7:   %s", b);
  tft.drawString(line, 6, 54, 2);
  if (target != nullptr && sighting.seen) {
    snprintf(line, sizeof(line), "Rede: %ld dBm  canal %ld  %s", static_cast<long>(sighting.rssi),
             static_cast<long>(sighting.channel), wifi::authSupported(sighting.auth) ? "" : "(nao suportada)");
  } else if (target != nullptr) {
    snprintf(line, sizeof(line), "Rede: nao apareceu na busca");
  } else {
    snprintf(line, sizeof(line), "Rede: nenhuma salva");
  }
  tft.drawString(line, 6, 72, 2);
  tft.setTextColor(accent, TFT_BLACK);
  snprintf(line, sizeof(line), "Conexao: %s", j);
  tft.drawString(line, 6, 94, 2);
  snprintf(line, sizeof(line), "Internet: %s", i);
  tft.drawString(line, 6, 112, 2);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString("Resultado completo: Web Flasher,", 6, 134, 2);
  tft.drawString("\"Ver resultado do teste de Wi-Fi\"", 6, 152, 2);
  ledAll(internet ? CRGB(0, 40, 0) : joinedWith >= 0 ? CRGB(40, 30, 0) : CRGB(40, 0, 0));
}

void runTest() {
  finished = false;
  ledAll(CRGB(0, 0, 40));
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Teste de Wi-Fi", 6, 4, 4);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString("Buscando redes e conectando.", 6, 40, 2);
  tft.drawString("Leva de 30 s a 2 min.", 6, 58, 2);

  Serial.printf("\nTESTE DE WI-FI: INICIO (T-Embed AI v%s)\n", T_EMBED_AI_VERSION);
  Serial.printf("Núcleo Arduino-ESP32 %d.%d.%d, ESP-IDF %s, MAC %s\n", ESP_ARDUINO_VERSION_MAJOR,
                ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH, ESP.getSdkVersion(),
                WiFi.macAddress().c_str());

  scanCore = ScanResult();
  scanFixed = ScanResult();
  for (uint8_t v = 0; v < kVariants; ++v) joins[v] = JoinResult();
  joinedWith = -1;
  net = NetResult();

  loadSaved();
  Serial.printf("Redes salvas nas Configurações: %u%s\n", savedCount, hasTyped ? " (+1 enviada pelo console)" : "");

  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.disconnect();
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setTxPower(WIFI_POWER_19_5dBm);
  delay(200);
  drainEvents(millis());

  runCoreScan();
  runFixedScan();
  pickTarget();
  if (target == nullptr) {
    Serial.println("\nNenhuma rede salva. Envie uma pelo console: wifi add \"nome\" \"senha\"");
  } else {
    for (uint8_t v = 0; v < kVariants; ++v) {
      if (tryJoin(v)) {
        joinedWith = static_cast<int8_t>(v);
        break;
      }
    }
    if (joinedWith >= 0) runNetworkTests();
  }
  WiFi.setTxPower(WIFI_POWER_19_5dBm);

  Serial.println("\nTESTE DE WI-FI: FIM");
  printSummary();
  drawSummary();
  lastSummary = millis();
  finished = true;
  while (Serial.available() > 0) Serial.read();  // commands typed during the run
}

// wifi add "nome" "senha" (the Web Flasher quotes with \" and \\).
bool parseQuoted(const char*& p, char* out, size_t capacity) {
  while (*p == ' ') ++p;
  if (*p != '"') return false;
  ++p;
  size_t used = 0;
  while (*p != '\0' && *p != '"') {
    char c = *p++;
    if (c == '\\' && *p != '\0') c = *p++;
    if (used + 1 >= capacity) return false;
    out[used++] = c;
  }
  if (*p != '"') return false;
  ++p;
  out[used] = '\0';
  return true;
}

void handleLine(char* line) {
  if (strcmp(line, "teste") == 0) {
    runTest();
    return;
  }
  if (strncmp(line, "wifi add ", 9) == 0) {
    const char* p = line + 9;
    Network network;
    if (!parseQuoted(p, network.ssid, sizeof(network.ssid)) ||
        !parseQuoted(p, network.password, sizeof(network.password)) || network.ssid[0] == '\0') {
      Serial.println("ERR uso: wifi add \"nome\" \"senha\"");
      return;
    }
    typed = network;
    hasTyped = true;
    memset(&network, 0, sizeof(network));
    Serial.println("OK rede recebida só para este teste (não fica salva)");
    runTest();
    return;
  }
  if (line[0] != '\0') Serial.println("ERR comandos: teste | wifi add \"nome\" \"senha\"");
}
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(20);

  const gpio_num_t chipSelects[] = {pins::kDisplayCs, pins::kSdCs, pins::kCc1101Cs, pins::kNrf24Cs};
  for (const gpio_num_t pin : chipSelects) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, HIGH);
  }
  pinMode(pins::kNrf24Ce, OUTPUT);
  digitalWrite(pins::kNrf24Ce, LOW);
  pinMode(pins::kBacklight, OUTPUT);
  digitalWrite(pins::kBacklight, LOW);
  pinMode(pins::kSharedPower, OUTPUT);
  digitalWrite(pins::kSharedPower, HIGH);
  pinMode(pins::kEncoderButton, INPUT_PULLUP);

  FastLED.addLeds<WS2812B, pins::kRgbData, GRB>(leds, pins::kRgbCount);
  FastLED.setBrightness(60);
  ledAll(CRGB(0, 0, 40));

  tft.init();
  tft.setRotation(3);
  tft.fillScreen(TFT_BLACK);
  digitalWrite(pins::kBacklight, HIGH);

  WiFi.onEvent(onEvent);
  delay(1500);  // time to open the serial port after the reset
  runTest();
}

void loop() {
  static char line[160];
  static size_t used = 0;
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      line[used] = '\0';
      used = 0;
      handleLine(line);
      memset(line, 0, sizeof(line));  // a password may have been in it
      continue;
    }
    if (used + 1 < sizeof(line)) line[used++] = static_cast<char>(c);
  }

  static uint32_t pressedAt = 0;
  if (digitalRead(pins::kEncoderButton) == LOW) {
    if (pressedAt == 0) pressedAt = millis();
  } else if (pressedAt != 0) {
    const bool press = millis() - pressedAt > 40;
    pressedAt = 0;
    if (press) runTest();
  }

  if (finished && millis() - lastSummary >= kSummaryEveryMs) {
    lastSummary = millis();
    printSummary();
  }
  delay(5);
}
