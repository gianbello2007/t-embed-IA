#include "apps/SettingsApp.h"

#include <esp_err.h>
#include <esp_heap_caps.h>

#include "core/AppManager.h"
#include "core/PowerManager.h"
#include "core/PowerPolicy.h"
#include "core/Version.h"
#include "hardware/Display.h"
#include "hardware/Input.h"
#include "hardware/Rgb.h"
#include "hardware/SpiBus.h"
#include "services/Settings.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"

namespace {
void formatDelay(uint16_t seconds, char* s, size_t n) {
  if (seconds == 0) {
    snprintf(s, n, "nunca");
  } else if (seconds < 60) {
    snprintf(s, n, "%u s", seconds);
  } else {
    snprintf(s, n, "%u min", seconds / 60);
  }
}

enum RootItem : uint8_t { kWifiItem, kAiItem, kNameItem, kDisplayItem, kInputItem, kTimeItem, kLedItem, kAboutItem };
}  // namespace

const char* SettingsApp::title() const {
  switch (page_) {
    case Page::kRoot:
      return "Configurações";
    case Page::kWifi:
      return "Wi-Fi";
    case Page::kSaved:
      return "Redes salvas";
    case Page::kWifiDiag:
      return "Diagnóstico do Wi-Fi";
    case Page::kDisplay:
      return "Tela";
    case Page::kInput:
      return "Encoder e botões";
    case Page::kTime:
      return "Data e hora";
    case Page::kLeds:
      return "LEDs";
    case Page::kAbout:
      return "Sobre";
  }
  return "Configurações";
}

void SettingsApp::onEnter() {
  open(startOnWifi_ ? Page::kWifi : Page::kRoot);
  startOnWifi_ = false;
}

void SettingsApp::onResume() {
  list_.setCount(rowCount());
}

void SettingsApp::open(Page page) {
  page_ = page;
  editing_ = false;
  confirmForget_ = -1;
  list_.reset(rowCount());
  if (page == Page::kWifi && services_->wifi->scanCount() == 0) {
    services_->wifi->requestScan();
  }
  invalidate();
}

uint16_t SettingsApp::rowCount() const {
  switch (page_) {
    case Page::kRoot:
      return aiPage_ != nullptr ? 8 : 7;
    case Page::kWifi:
      return 4 + services_->wifi->scanCount();
    case Page::kSaved:
      return max<uint16_t>(1, services_->wifi->knownCount());
    case Page::kWifiDiag: {
      DiagRow rows[kDiagRowMax];
      return diagRows(rows);
    }
    case Page::kDisplay:
      return 7;
    case Page::kInput:
      return 3;
    case Page::kTime:
      return 3;
    case Page::kLeds:
      return 1;
    case Page::kAbout:
      return 5;
  }
  return 0;
}

bool SettingsApp::animating() const {
  return list_.animating() || services_->wifi->state() == WiFiService::State::kScanning ||
         services_->wifi->state() == WiFiService::State::kConnecting;
}

void SettingsApp::tick() {
  // Keep the network list in step with background scans.
  if (page_ == Page::kWifi && services_->wifi->scanCompletedAt() != scanSeenAt_) {
    scanSeenAt_ = services_->wifi->scanCompletedAt();
    list_.setCount(rowCount());
    invalidate();
  }
  // The diagnostic page follows the attempt as it happens.
  if (page_ == Page::kWifiDiag && millis() - diagDrawnAt_ >= 1000) {
    diagDrawnAt_ = millis();
    list_.setCount(rowCount());
    invalidate();
  }
}

uint8_t SettingsApp::diagRows(DiagRow* out) const {
  uint8_t count = 0;
  out[count++] = DiagRow::kState;
  const wifi::Advice advice = services_->wifi->advice();
  if (advice.lines[0][0] != '\0') out[count++] = DiagRow::kAdvice0;
  if (advice.lines[1][0] != '\0') out[count++] = DiagRow::kAdvice1;
  if (advice.lines[2][0] != '\0') out[count++] = DiagRow::kAdvice2;
  out[count++] = DiagRow::kSaved;
  out[count++] = DiagRow::kScan;
  const WiFiService::Diag d = services_->wifi->diag();
  if (d.driverError != 0 || d.scanDriverFailed) out[count++] = DiagRow::kDriver;
  out[count++] = DiagRow::kFailure;
  out[count++] = DiagRow::kCodes;
  out[count++] = DiagRow::kMemory;
  out[count++] = DiagRow::kRetry;
  return count;
}

ListRow SettingsApp::diagRow(uint16_t index, char* s, size_t n) {
  ListRow r;
  WiFiService& wifi = *services_->wifi;
  DiagRow rows[kDiagRowMax];
  const uint8_t count = diagRows(rows);
  if (index >= count) return r;
  const WiFiService::Diag d = wifi.diag();
  const wifi::Advice advice = wifi.advice();
  switch (rows[index]) {
    case DiagRow::kState:
      r.title = "Estado";
      if (wifi.connected()) {
        snprintf(s, n, "conectado · %ld dBm", static_cast<long>(wifi.rssi()));
        r.detailColor = theme::kGood;
      } else if (wifi.state() == WiFiService::State::kConnecting) {
        snprintf(s, n, "%s %u de %u", d.joinedNow ? "pedindo IP ·" : "tentativa", d.tries, wifi::kMaxTries);
        r.detailColor = theme::kWarning;
      } else if (wifi.state() == WiFiService::State::kIdle) {
        snprintf(s, n, "nova rodada em %lu s", static_cast<unsigned long>((d.retryInMs + 999) / 1000));
      } else {
        snprintf(s, n, "%s", wifi.stateLabel());
      }
      break;
    case DiagRow::kAdvice0:
    case DiagRow::kAdvice1:
    case DiagRow::kAdvice2:
      r.title = advice.lines[static_cast<uint8_t>(rows[index]) - static_cast<uint8_t>(DiagRow::kAdvice0)];
      r.titleColor = theme::kWarning;
      break;
    case DiagRow::kSaved:
      if (wifi.knownCount() == 0) {
        r.title = "Rede salva";
        snprintf(s, n, "nenhuma");
      } else if (!d.scanned) {
        r.title = "Rede salva";
        snprintf(s, n, "sem busca ainda");
      } else if (d.savedSeen) {
        r.title = d.savedSsid;
        snprintf(s, n, "%ld dBm · c%ld · %s", static_cast<long>(d.savedRssi), static_cast<long>(d.savedChannel),
                 wifi::authLabel(d.savedAuth));
        if (!wifi::authSupported(d.savedAuth) || d.savedRssi < -80) r.detailColor = theme::kError;
      } else {
        r.title = "Rede salva";
        snprintf(s, n, "%s", d.scanFinished ? "não apareceu" : "busca incompleta");
        r.detailColor = theme::kError;
      }
      break;
    case DiagRow::kScan:
      r.title = "Última busca";
      if (!d.scanned) {
        snprintf(s, n, "—");
      } else if (d.scanFinished) {
        snprintf(s, n, "%d redes em %lu,%lu s", static_cast<int>(d.scanFound),
                 static_cast<unsigned long>(d.scanMs / 1000), static_cast<unsigned long>(d.scanMs % 1000 / 100));
      } else {
        snprintf(s, n, "parou em %lu s", static_cast<unsigned long>(d.scanMs / 1000));
        r.detailColor = theme::kError;
      }
      break;
    case DiagRow::kDriver: {
      // esp_err_t names without the common prefix, to fit the row.
      const char* name = d.driverError != 0 ? esp_err_to_name(static_cast<esp_err_t>(d.driverError)) : "falha";
      if (strncmp(name, "ESP_ERR_", 8) == 0) name += 8;
      r.title = "Driver recusou";
      snprintf(s, n, "%s · %s", d.driverError != 0 ? d.driverStep : "busca", name);
      r.detailColor = theme::kError;
      break;
    }
    case DiagRow::kFailure:
      r.title = "Última falha";
      if (d.failedAttempts == 0) {
        snprintf(s, n, "nenhuma");
      } else {
        snprintf(s, n, "%s", d.reason != 0 ? wifi::reasonLabel(d.reason) : d.joined ? "sem IP (DHCP)" : "tempo esgotado");
        if (d.failing) r.detailColor = theme::kError;
      }
      break;
    case DiagRow::kCodes: {
      r.title = "Falhas · códigos";
      size_t used = static_cast<size_t>(snprintf(s, n, "%u", d.failedAttempts));
      for (uint8_t i = 0; i < d.codeCount && used + 1 < n; ++i) {
        const int written = snprintf(s + used, n - used, i == 0 ? " · %u" : ",%u", d.codes[i]);
        if (written < 0) break;
        used += static_cast<size_t>(written);
      }
      break;
    }
    case DiagRow::kMemory:
      r.title = "Memória interna";
      snprintf(s, n, "%u KB · bloco %u KB", static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
               static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
      break;
    case DiagRow::kRetry:
      r.title = "Tentar conectar agora";
      r.titleColor = theme::kAccent;
      r.chevron = true;
      break;
  }
  r.detail = s[0] != '\0' ? s : nullptr;
  return r;
}

ListRow SettingsApp::row(uint16_t index, char* s, size_t n) {
  ListRow r;
  SettingsData& cfg = services_->settings->data();
  WiFiService& wifi = *services_->wifi;
  switch (page_) {
    case Page::kRoot: {
      uint8_t item = index;
      if (aiPage_ == nullptr && item >= kAiItem) ++item;
      r.chevron = true;
      r.hasIcon = true;
      switch (item) {
        case kWifiItem:
          r.title = "Wi-Fi";
          r.icon = Icon::kWifi;
          snprintf(s, n, "%s", wifi.connected() ? wifi.currentSsid() : wifi.stateLabel());
          break;
        case kAiItem:
          r.title = "Inteligência artificial";
          r.icon = Icon::kAi;
          break;
        case kNameItem:
          r.title = "Seu nome";
          r.icon = Icon::kPencil;
          snprintf(s, n, "%s", cfg.userName[0] != '\0' ? cfg.userName : "para a saudação");
          break;
        case kDisplayItem:
          r.title = "Tela";
          r.icon = Icon::kDisplay;
          snprintf(s, n, "brilho %u/16", cfg.brightness);
          break;
        case kInputItem:
          r.title = "Encoder e botões";
          r.icon = Icon::kDial;
          break;
        case kTimeItem:
          r.title = "Data e hora";
          r.icon = Icon::kClock;
          snprintf(s, n, "%s", services_->clock->valid() ? "sincronizada" : "sem hora");
          break;
        case kLedItem:
          r.title = "LEDs";
          r.icon = Icon::kLight;
          break;
        case kAboutItem:
          r.title = "Sobre";
          r.icon = Icon::kInfo;
          snprintf(s, n, "v%s", kFirmwareVersion);
          break;
      }
      break;
    }

    case Page::kWifi: {
      const uint8_t scanCount = wifi.scanCount();
      r.hasIcon = true;
      r.icon = Icon::kWifi;
      if (index == 0) {
        r.title = "Wi-Fi";
        r.icon = Icon::kPower;
        const bool off = wifi.state() == WiFiService::State::kDisabled ||
                         wifi.state() == WiFiService::State::kOff;
        if (off) {
          snprintf(s, n, "desligado");
        } else if (!wifi.connected() && wifi.lastReason() != 0) {
          // Why the last attempt failed or the connection dropped.
          snprintf(s, n, "%s · %s", wifi.stateLabel(), wifi::reasonLabel(wifi.lastReason()));
        } else {
          snprintf(s, n, "%s", wifi.stateLabel());
        }
        r.detailColor = wifi.connected() ? theme::kGood : 0;
      } else if (index == 1) {
        r.title = "Buscar redes";
        r.icon = Icon::kRefresh;
        if (wifi.state() == WiFiService::State::kScanning) {
          snprintf(s, n, "procurando…");
        } else if (wifi.scanCompletedAt() > 0) {
          snprintf(s, n, "%u encontrada(s)", scanCount);
        }
      } else if (index < 2 + scanCount) {
        const WiFiService::ScanResult& net = wifi.scanResult(index - 2);
        r.title = net.ssid;
        const bool current = wifi.connected() && strcmp(net.ssid, wifi.currentSsid()) == 0;
        snprintf(s, n, "%s%s%ld dBm", current ? "conectada · " : net.known ? "salva · " : "",
                 net.secure ? "" : "aberta · ", static_cast<long>(net.rssi));
        r.titleColor = current ? theme::kGood : 0;
      } else if (index == 2 + scanCount) {
        r.title = "Redes salvas";
        r.icon = Icon::kStar;
        r.chevron = true;
        snprintf(s, n, "%u", wifi.knownCount());
      } else {
        r.title = "Diagnóstico";
        r.icon = Icon::kInfo;
        r.chevron = true;
        if (!wifi.connected() && wifi.diag().failing) {
          snprintf(s, n, "ver o motivo");
          r.detailColor = theme::kWarning;
        }
      }
      break;
    }

    case Page::kWifiDiag:
      return diagRow(index, s, n);

    case Page::kSaved:
      if (wifi.knownCount() == 0) {
        r.title = "Nenhuma rede salva";
        r.titleColor = theme::kTextFaint;
      } else {
        r.title = wifi.knownSsid(index);
        if (confirmForget_ == index) {
          snprintf(s, n, "pressione para esquecer");
          r.detailColor = theme::kError;
        } else if (wifi.connected() && strcmp(wifi.currentSsid(), r.title) == 0) {
          snprintf(s, n, "conectada");
          r.detailColor = theme::kGood;
        }
      }
      break;

    case Page::kDisplay:
      switch (index) {
        case 0:
          r.title = "Brilho";
          snprintf(s, n, editing_ ? "◀ %u/16 ▶" : "%u/16", cfg.brightness);
          r.detailColor = editing_ ? theme::kAccent : 0;
          break;
        case 1:
          r.title = "Escurecer após";
          formatDelay(cfg.screenTimeoutS, s, n);
          break;
        case 2:
          r.title = "Desligar a tela após";
          formatDelay(cfg.screenOffS, s, n);
          break;
        case 3:
          r.title = "Economia de energia";
          snprintf(s, n, "%s", cfg.powerSave ? "sim" : "não");
          break;
        case 4:
          r.title = "Inverter cores";
          snprintf(s, n, "%s", cfg.invertColors ? "sim" : "não");
          break;
        case 5:
          r.title = "Trocar vermelho e azul";
          snprintf(s, n, "%s", cfg.swapRedBlue ? "sim" : "não");
          break;
        case 6:
          r.title = "Velocidade da tela";
          snprintf(s, n, "%s", cfg.fastDisplay ? "rápida (80 MHz)" : "segura (40 MHz)");
          break;
      }
      break;

    case Page::kInput:
      if (index == 0) {
        r.title = "Inverter giro do encoder";
        snprintf(s, n, "%s", cfg.invertEncoder ? "sim" : "não");
      } else if (index == 2) {
        r.title = "Jeito de escrever";
        snprintf(s, n, "%s", cfg.gridKeyboard ? "grade" : "previsão");
      } else {
        r.title = "Sensibilidade";
        snprintf(s, n, "%s", cfg.encoderStep == 1 ? "alta" : cfg.encoderStep == 4 ? "baixa" : "normal");
      }
      break;

    case Page::kTime:
      if (index == 0) {
        r.title = "Fuso horário";
        snprintf(s, n, "%s", services_->settings->timezoneLabel());
      } else if (index == 1) {
        r.title = "Sincronização";
        snprintf(s, n, "%s", services_->clock->valid() ? "NTP ok" : "aguardando Wi-Fi");
        r.detailColor = services_->clock->valid() ? theme::kGood : theme::kWarning;
      } else {
        r.title = "Agora";
        services_->clock->formatStamp(s, n);
      }
      break;

    case Page::kLeds:
      r.title = "Brilho dos LEDs";
      snprintf(s, n, editing_ ? "◀ %u%% ▶" : "%u%%", cfg.ledBrightness * 100 / 255);
      r.detailColor = editing_ ? theme::kAccent : 0;
      break;

    case Page::kAbout:
      switch (index) {
        case 0:
          r.title = "T-Embed AI";
          snprintf(s, n, "v%s", kFirmwareVersion);
          break;
        case 1:
          r.title = "Placa";
          snprintf(s, n, "LILYGO T-Embed CC1101");
          break;
        case 2:
          r.title = "Licença";
          snprintf(s, n, "MIT");
          break;
        case 3:
          r.title = "Fontes";
          snprintf(s, n, "Inter · Source Serif · DejaVu");
          break;
        case 4:
          r.title = "Console USB";
          snprintf(s, n, "115200 baud · help");
          break;
      }
      break;
  }
  r.detail = s[0] != '\0' ? s : nullptr;
  return r;
}

void SettingsApp::applyDisplay() {
  SettingsData& cfg = services_->settings->data();
  services_->display->setBacklight(cfg.brightness);
  // Panel commands go over the SPI bus the MicroSD shares.
  if (!services_->spi->lock(pdMS_TO_TICKS(500))) return;
  services_->display->applyPanelOptions(cfg.invertColors, cfg.swapRedBlue);
  services_->spi->unlock();
}

void SettingsApp::applyInput() {
  SettingsData& cfg = services_->settings->data();
  services_->input->configure(cfg.invertEncoder, cfg.encoderStep);
}

bool SettingsApp::adjust(uint16_t index, int8_t direction) {
  SettingsData& cfg = services_->settings->data();
  if (page_ == Page::kDisplay && index == 0) {
    cfg.brightness = constrain(cfg.brightness + direction, 1, 16);
    services_->display->setBacklight(cfg.brightness);
    return true;
  }
  if (page_ == Page::kLeds && index == 0) {
    cfg.ledBrightness = constrain(cfg.ledBrightness + direction * 13, 0, 255);
    services_->rgb->setBrightness(cfg.ledBrightness);
    return true;
  }
  return false;
}

void SettingsApp::connectTo(uint8_t scanIndex) {
  WiFiService& wifi = *services_->wifi;
  const WiFiService::ScanResult& net = wifi.scanResult(scanIndex);
  char ssid[WiFiService::kSsidMax + 1];
  strncpy(ssid, net.ssid, sizeof(ssid) - 1);
  ssid[sizeof(ssid) - 1] = '\0';

  if (net.known || !net.secure) {
    if (!net.known) wifi.addNetwork(ssid, "");
    wifi.connectNow();
    services_->apps->toast("Conectando…", theme::kAccent);
    return;
  }
  Keyboard::Options options;
  options.prompt = "Senha do Wi-Fi";
  options.password = true;
  options.maxBytes = WiFiService::kPasswordMax;
  options.okLabel = "Conectar";
  String target(ssid);
  keyboard_.open(options, [this, target](bool accepted, const String& text) {
    if (!accepted) return;
    switch (services_->wifi->addNetwork(target.c_str(), text.c_str())) {
      case WiFiService::AddResult::kAdded:
      case WiFiService::AddResult::kUpdated:
        services_->wifi->connectNow();
        services_->apps->toast("Rede salva. Conectando…", theme::kGood);
        break;
      case WiFiService::AddResult::kInvalid:
        services_->apps->toast("A senha precisa de 8 a 64 caracteres", theme::kError);
        break;
      case WiFiService::AddResult::kFull:
        services_->apps->toast("Limite de 5 redes: esqueça uma antes", theme::kError);
        break;
      case WiFiService::AddResult::kStorageError:
        services_->apps->toast("Falha ao gravar na memória", theme::kError);
        break;
    }
  });
  services_->apps->push(&keyboard_);
}

void SettingsApp::editName() {
  SettingsData& cfg = services_->settings->data();
  Keyboard::Options options;
  options.prompt = "Como devo chamar você?";
  options.initial = String(cfg.userName);
  options.maxBytes = sizeof(cfg.userName) - 1;
  options.okLabel = "Salvar";
  options.kind = Keyboard::Kind::kText;
  keyboard_.open(options, [this](bool accepted, const String& text) {
    if (!accepted) return;
    String name(text);
    name.trim();
    SettingsData& data = services_->settings->data();
    strncpy(data.userName, name.c_str(), sizeof(data.userName) - 1);
    data.userName[sizeof(data.userName) - 1] = '\0';
    services_->settings->save();
    services_->apps->toast(name.length() > 0 ? "Prazer em conhecer você!" : "Nome removido", theme::kGood);
  });
  services_->apps->push(&keyboard_);
}

void SettingsApp::activate(uint16_t index) {
  SettingsData& cfg = services_->settings->data();
  WiFiService& wifi = *services_->wifi;
  switch (page_) {
    case Page::kRoot: {
      uint8_t item = index;
      if (aiPage_ == nullptr && item >= kAiItem) ++item;
      switch (item) {
        case kWifiItem:
          open(Page::kWifi);
          break;
        case kAiItem:
          if (aiPage_ != nullptr) services_->apps->push(aiPage_);
          break;
        case kNameItem:
          editName();
          break;
        case kDisplayItem:
          open(Page::kDisplay);
          break;
        case kInputItem:
          open(Page::kInput);
          break;
        case kTimeItem:
          open(Page::kTime);
          break;
        case kLedItem:
          open(Page::kLeds);
          break;
        case kAboutItem:
          open(Page::kAbout);
          break;
      }
      return;
    }
    case Page::kWifi: {
      const uint8_t scanCount = wifi.scanCount();
      if (index == 0) {
        if (wifi.state() == WiFiService::State::kDisabled || wifi.state() == WiFiService::State::kOff) {
          if (wifi.configured()) {
            wifi.connectNow();
            services_->apps->toast("Wi-Fi ligado", theme::kGood);
          } else {
            services_->apps->toast("Escolha uma rede abaixo", theme::kWarning);
          }
        } else {
          wifi.disconnect();
          services_->apps->toast("Wi-Fi desligado");
        }
      } else if (index == 1) {
        wifi.requestScan();
      } else if (index < 2 + scanCount) {
        connectTo(index - 2);
      } else if (index == 2 + scanCount) {
        open(Page::kSaved);
      } else {
        open(Page::kWifiDiag);
      }
      return;
    }
    case Page::kWifiDiag: {
      DiagRow rows[kDiagRowMax];
      const uint8_t count = diagRows(rows);
      if (index < count && rows[index] == DiagRow::kRetry) {
        if (!wifi.configured()) {
          services_->apps->toast("Nenhuma rede salva", theme::kWarning);
        } else if (wifi.connected()) {
          services_->apps->toast("Já conectado", theme::kGood);
        } else {
          wifi.connectNow();
          services_->apps->toast("Procurando a rede…");
        }
      }
      return;
    }
    case Page::kSaved:
      if (wifi.knownCount() == 0) return;
      if (confirmForget_ == static_cast<int16_t>(index)) {
        char ssid[WiFiService::kSsidMax + 1];
        strncpy(ssid, wifi.knownSsid(index), sizeof(ssid) - 1);
        ssid[sizeof(ssid) - 1] = '\0';
        wifi.forgetNetwork(ssid);
        confirmForget_ = -1;
        list_.setCount(rowCount());
        services_->apps->toast("Rede esquecida");
      } else {
        confirmForget_ = index;
      }
      return;
    case Page::kDisplay:
      if (index == 0) {
        editing_ = !editing_;
      } else if (index == 1) {
        cfg.screenTimeoutS = power::nextOption(power::kDimOptions, power::kDimOptionCount, cfg.screenTimeoutS);
      } else if (index == 2) {
        cfg.screenOffS = power::nextOption(power::kOffOptions, power::kOffOptionCount, cfg.screenOffS);
      } else if (index == 3) {
        cfg.powerSave = !cfg.powerSave;
        if (services_->power != nullptr) services_->power->settingsChanged();
      } else if (index == 4) {
        cfg.invertColors = !cfg.invertColors;
        applyDisplay();
      } else if (index == 5) {
        cfg.swapRedBlue = !cfg.swapRedBlue;
        applyDisplay();
      } else {
        cfg.fastDisplay = !cfg.fastDisplay;
        services_->display->setFastBus(cfg.fastDisplay);
      }
      services_->settings->save();
      return;
    case Page::kInput:
      if (index == 0) {
        cfg.invertEncoder = !cfg.invertEncoder;
      } else if (index == 2) {
        cfg.gridKeyboard = !cfg.gridKeyboard;
      } else {
        cfg.encoderStep = cfg.encoderStep == 2 ? 4 : cfg.encoderStep == 4 ? 1 : 2;
      }
      applyInput();
      services_->settings->save();
      return;
    case Page::kTime:
      if (index == 0) {
        cfg.timezone = (cfg.timezone + 1) % Settings::kTimezoneCount;
        services_->clock->setTimezone(services_->settings->timezonePosix());
        services_->settings->save();
      }
      return;
    case Page::kLeds:
      editing_ = !editing_;
      services_->settings->save();
      return;
    case Page::kAbout:
      return;
  }
}

bool SettingsApp::handle(const InputEvent& event) {
  const uint16_t index = list_.selected();
  const bool rotate = event.type == InputEventType::kRotateClockwise ||
                      event.type == InputEventType::kRotateCounterClockwise;
  if (editing_ && rotate) {
    adjust(index, event.type == InputEventType::kRotateClockwise ? 1 : -1);
    return true;
  }
  if (rotate) {
    confirmForget_ = -1;
    return list_.handle(event);
  }
  if (event.type == InputEventType::kPrimaryClick) {
    activate(index);
    return true;
  }
  if (event.type == InputEventType::kBackClick) {
    if (editing_) {
      editing_ = false;
      services_->settings->save();
      return true;
    }
    if (page_ == Page::kSaved || page_ == Page::kWifiDiag) {
      open(Page::kWifi);
      return true;
    }
    if (page_ != Page::kRoot) {
      open(Page::kRoot);
      return true;
    }
  }
  return false;  // back on the root page closes the app
}

void SettingsApp::draw(Gfx& gfx) {
  if (list_.count() != rowCount()) list_.setCount(rowCount());
  list_.draw(gfx, theme::kContentTop + 2, theme::kContentHeight - 2,
             [this](uint16_t i, char* s, size_t n) { return row(i, s, n); });
}
