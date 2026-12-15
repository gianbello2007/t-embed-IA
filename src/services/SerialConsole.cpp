#include "services/SerialConsole.h"

#include <esp_heap_caps.h>

#include "ai/AiConfig.h"
#include "core/HealthMonitor.h"

namespace {
// Splits `line` in place.  Returns the number of arguments, or -1 on an
// unterminated quote.
int tokenize(char* line, char* argv[], uint8_t maxArgs) {
  int argc = 0;
  char* read = line;
  while (*read != '\0') {
    while (*read == ' ' || *read == '\t') ++read;
    if (*read == '\0') break;
    if (argc >= maxArgs) return argc;
    char* write = read;
    argv[argc++] = write;
    if (*read == '"') {
      ++read;
      while (*read != '"') {
        if (*read == '\0') return -1;
        if (*read == '\\' && (read[1] == '"' || read[1] == '\\')) ++read;
        *write++ = *read++;
      }
      ++read;  // closing quote
    } else {
      while (*read != '\0' && *read != ' ' && *read != '\t') *write++ = *read++;
    }
    const bool atEnd = *read == '\0';
    *write = '\0';
    if (!atEnd) ++read;
  }
  return argc;
}

void printQuoted(const char* text) {
  Serial.print('"');
  for (const char* c = text; *c != '\0'; ++c) {
    if (*c == '"' || *c == '\\') Serial.print('\\');
    Serial.print(*c);
  }
  Serial.print('"');
}
}  // namespace

void SerialConsole::begin(WiFiService& wifi, Battery& battery, AiConfig& ai) {
  wifi_ = &wifi;
  battery_ = &battery;
  ai_ = &ai;
  Serial.println("Console: digite 'help' para ver os comandos");
}

void SerialConsole::tick() {
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') continue;
    if (c == '\n') {
      line_[length_] = '\0';
      if (overflow_) {
        Serial.println("ERR linha muito longa");
      } else if (length_ > 0) {
        execute(line_);
      }
      // Wipe the buffer: it may have held a password.
      memset(line_, 0, sizeof(line_));
      length_ = 0;
      overflow_ = false;
      continue;
    }
    if (length_ < kLineMax) {
      line_[length_++] = c;
    } else {
      overflow_ = true;
    }
  }

  if (scanWatch_ && wifi_->state() != WiFiService::State::kScanning &&
      wifi_->scanCompletedAt() >= scanRequestedAt_ && millis() - scanRequestedAt_ > 50) {
    scanWatch_ = false;
    printScan();
  }
}

void SerialConsole::execute(char* line) {
  char* argv[kMaxArgs] = {};
  const int argc = tokenize(line, argv, kMaxArgs);
  if (argc < 0) {
    Serial.println("ERR aspas sem fechamento");
    return;
  }
  if (argc == 0) return;

  const char* command = argv[0];
  if (strcmp(command, "help") == 0) {
    Serial.println("OK comandos: status | battery | diag | wifi list | wifi scan | wifi connect |");
    Serial.println("   wifi diag | wifi disconnect | wifi add \"ssid\" \"senha\" | wifi forget \"ssid\" |");
    Serial.println("   ai status | ai provider claude|gemini | ai model claude|gemini \"id\" |");
    Serial.println("   ai key claude|gemini \"chave\" | ai forget claude|gemini");
    return;
  }
  if (strcmp(command, "ai") == 0) {
    executeAi(argc, argv);
    return;
  }
  if (strcmp(command, "status") == 0) {
    printStatus();
    return;
  }
  if (strcmp(command, "battery") == 0) {
    printBattery();
    return;
  }
  if (strcmp(command, "diag") == 0) {
    if (health_ == nullptr) {
      Serial.println("ERR monitor de saúde indisponível");
      return;
    }
    const PString report = health_->report();
    Serial.println("OK relatório de diagnóstico");
    Serial.write(reinterpret_cast<const uint8_t*>(report.data()), report.size());
    Serial.println();
    return;
  }
  if (strcmp(command, "wifi") != 0 || argc < 2) {
    Serial.println("ERR comando desconhecido; digite 'help'");
    return;
  }

  const char* sub = argv[1];
  if (strcmp(sub, "list") == 0) {
    Serial.printf("OK %u rede(s) conhecida(s)\n", wifi_->knownCount());
    for (uint8_t i = 0; i < wifi_->knownCount(); ++i) {
      Serial.print("  ");
      printQuoted(wifi_->knownSsid(i));
      Serial.println();
    }
  } else if (strcmp(sub, "scan") == 0) {
    scanRequestedAt_ = millis();
    scanWatch_ = true;
    wifi_->requestScan();
    Serial.println("OK procurando redes...");
  } else if (strcmp(sub, "diag") == 0) {
    char text[768];
    wifi_->formatDiag(text, sizeof(text), true);
    Serial.println("OK diagnóstico do Wi-Fi");
    Serial.print(text);
  } else if (strcmp(sub, "connect") == 0) {
    wifi_->connectNow();
    Serial.println(wifi_->configured() ? "OK conectando" : "ERR nenhuma rede conhecida");
  } else if (strcmp(sub, "disconnect") == 0) {
    wifi_->disconnect();
    Serial.println("OK Wi-Fi desligado ate 'wifi connect' ou reinicio");
  } else if (strcmp(sub, "add") == 0) {
    if (argc < 3) {
      Serial.println("ERR uso: wifi add \"ssid\" \"senha\"");
      return;
    }
    const char* password = argc >= 4 ? argv[3] : "";
    switch (wifi_->addNetwork(argv[2], password)) {
      case WiFiService::AddResult::kAdded:
        Serial.print("OK rede salva: ");
        break;
      case WiFiService::AddResult::kUpdated:
        Serial.print("OK rede atualizada: ");
        break;
      case WiFiService::AddResult::kInvalid:
        Serial.println("ERR SSID com 1-32 caracteres; senha vazia ou com 8-64 caracteres");
        return;
      case WiFiService::AddResult::kFull:
        Serial.printf("ERR limite de %u redes; use 'wifi forget'\n", WiFiService::kMaxKnown);
        return;
      case WiFiService::AddResult::kStorageError:
        Serial.println("ERR falha ao gravar na NVS");
        return;
    }
    printQuoted(argv[2]);
    Serial.println();
  } else if (strcmp(sub, "forget") == 0) {
    if (argc < 3) {
      Serial.println("ERR uso: wifi forget \"ssid\"");
      return;
    }
    Serial.println(wifi_->forgetNetwork(argv[2]) ? "OK rede removida" : "ERR rede nao encontrada");
  } else {
    Serial.println("ERR subcomando de wifi desconhecido; digite 'help'");
  }
}

void SerialConsole::executeAi(int argc, char* argv[]) {
  const char* sub = argc >= 2 ? argv[1] : "status";
  AiProviderId provider = AiProviderId::kClaude;
  const bool hasProvider = argc >= 3 && AiConfig::parseProvider(argv[2], provider);

  if (strcmp(sub, "status") == 0) {
    const AiPreferences& prefs = ai_->prefs();
    Serial.printf("OK IA: provedor %s\n", AiConfig::providerName(prefs.provider));
    for (uint8_t i = 0; i < kAiProviderCount; ++i) {
      const AiProviderId id = static_cast<AiProviderId>(i);
      char hint[24];
      ai_->keyHint(id, hint, sizeof(hint));
      Serial.printf("  %s: modelo %s, chave %s\n", AiConfig::providerName(id), ai_->model(id), hint);
    }
    Serial.printf("  esforco %s, max %u tokens, estilo %s, fallback %s\n",
                  AiConfig::effortLabel(prefs.effort), prefs.maxTokens,
                  prefs.style == 1 ? "detalhado" : "conciso", prefs.fallback ? "sim" : "nao");
    return;
  }
  if (!hasProvider) {
    Serial.println("ERR informe o provedor: claude ou gemini");
    return;
  }
  if (strcmp(sub, "provider") == 0) {
    ai_->prefs().provider = provider;
    Serial.println(ai_->save() ? "OK provedor definido" : "ERR falha ao gravar na NVS");
  } else if (strcmp(sub, "model") == 0) {
    if (argc < 4 || strlen(argv[3]) == 0 || strlen(argv[3]) > 63) {
      Serial.println("ERR uso: ai model claude|gemini \"id-do-modelo\"");
      return;
    }
    ai_->setModel(provider, argv[3]);
    Serial.println(ai_->save() ? "OK modelo definido" : "ERR falha ao gravar na NVS");
  } else if (strcmp(sub, "key") == 0) {
    if (argc < 4) {
      Serial.println("ERR uso: ai key claude|gemini \"chave\"");
      return;
    }
    switch (ai_->setKey(provider, argv[3])) {
      case AiConfig::KeyResult::kSaved:
        Serial.println("OK chave salva");
        break;
      case AiConfig::KeyResult::kInvalid:
        Serial.println("ERR chave invalida (20 a 220 caracteres, sem espacos)");
        break;
      case AiConfig::KeyResult::kStorageError:
        Serial.println("ERR falha ao gravar na NVS");
        break;
    }
    memset(argv[3], 0, strlen(argv[3]));
  } else if (strcmp(sub, "forget") == 0) {
    Serial.println(ai_->clearKey(provider) ? "OK chave apagada" : "ERR falha ao apagar");
  } else {
    Serial.println("ERR subcomando de ai desconhecido; digite 'help'");
  }
}

void SerialConsole::printStatus() {
  Serial.printf("OK T-Embed AI | heap %u KB | PSRAM %u KB | uptime %lus\n",
                ESP.getFreeHeap() / 1024, heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024,
                millis() / 1000);
  Serial.printf("  Wi-Fi: %s", wifi_->stateLabel());
  if (wifi_->connected()) {
    Serial.print(" a ");
    printQuoted(wifi_->currentSsid());
    Serial.printf(", IP %s, %ld dBm", wifi_->ipAddress().c_str(),
                  static_cast<long>(wifi_->rssi()));
  }
  Serial.printf(" | %u rede(s) conhecida(s)\n", wifi_->knownCount());
  printBattery();
}

void SerialConsole::printScan() {
  Serial.printf("OK %u rede(s) encontrada(s)\n", wifi_->scanCount());
  for (uint8_t i = 0; i < wifi_->scanCount(); ++i) {
    const WiFiService::ScanResult& result = wifi_->scanResult(i);
    Serial.printf("  %4ld dBm %s%s ", static_cast<long>(result.rssi),
                  result.secure ? "WPA " : "aberta ", result.known ? "[salva]" : "");
    printQuoted(result.ssid);
    Serial.println();
  }
}

void SerialConsole::printBattery() {
  const Battery::Reading& r = battery_->reading();
  if (!r.gaugePresent) {
    Serial.println("  Bateria: medidor BQ27220 nao detectado");
    return;
  }
  if (!r.valid) {
    Serial.println("  Bateria: leitura do BQ27220 falhou");
    return;
  }
  Serial.printf("  Bateria: %u%% | %u mV | %d mA | %.1f C | %u/%u mAh | saude %u%%\n",
                r.percent, r.millivolts, r.milliamps, r.temperatureC, r.remainingMah,
                r.fullMah, r.healthPercent);
  Serial.printf("  Carga: %s | USB %s", Battery::chargeLabel(r.charge),
                r.usbPower ? "presente" : "ausente");
  if (r.milliamps < 0 && r.minutesToEmpty != Battery::kNotAvailable) {
    Serial.printf(" | autonomia ~%u min", r.minutesToEmpty);
  } else if (r.milliamps > 0 && r.minutesToFull != Battery::kNotAvailable) {
    Serial.printf(" | cheia em ~%u min", r.minutesToFull);
  }
  Serial.println();
}
