#include "ui/HomeScreen.h"

#include <esp_heap_caps.h>

namespace {
constexpr uint16_t kBackground = TFT_BLACK;
constexpr uint16_t kSurface = 0x2104;  // #202020
constexpr uint16_t kText = TFT_WHITE;
constexpr uint16_t kMuted = TFT_LIGHTGREY;
constexpr uint16_t kAccent = 0x6D9F;  // blue-grey, readable on the IPS panel
constexpr uint16_t kGood = 0x05E0;
constexpr uint16_t kBad = 0xF800;
constexpr uint16_t kWarning = 0xFD20;

constexpr int16_t kHeaderHeight = 28;
constexpr int16_t kFooterHeight = 22;
constexpr uint8_t kNetworkRows = 4;

struct LauncherEntry {
  const char* name;
  HomeScreen::Page page;
};
constexpr LauncherEntry kEntries[] = {
    {"Sistema", HomeScreen::Page::kSystem},   {"Arquivos", HomeScreen::Page::kStorage},
    {"Rede", HomeScreen::Page::kNetwork},     {"Bateria", HomeScreen::Page::kBattery},
    {"Hardware", HomeScreen::Page::kHardware}};
constexpr uint8_t kEntryCount = sizeof(kEntries) / sizeof(kEntries[0]);

uint8_t signalBars(int32_t rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -67) return 3;
  if (rssi >= -78) return 2;
  return 1;
}
}  // namespace

void HomeScreen::begin(Display& display, const Services& services) {
  display_ = &display;
  services_ = services;
  sprite_ = new TFT_eSprite(&display.tft());
  sprite_->setColorDepth(16);
  // 320 x 170 x 2 bytes = 106 KB; TFT_eSPI places it in PSRAM when present.
  if (sprite_->createSprite(display.tft().width(), display.tft().height()) == nullptr) {
    Serial.println("UI: sem memoria para o buffer de tela; desenhando direto");
    delete sprite_;
    sprite_ = nullptr;
  }
  refresh();
}

TFT_eSPI& HomeScreen::canvas() {
  return sprite_ != nullptr ? static_cast<TFT_eSPI&>(*sprite_) : display_->tft();
}

void HomeScreen::present() {
  if (sprite_ != nullptr) {
    sprite_->pushSprite(0, 0);
  }
}

void HomeScreen::drawBatteryBadge(int16_t rightX, int16_t y) {
  TFT_eSPI& tft = canvas();
  const Battery::Reading* r = services_.battery == nullptr ? nullptr : &services_.battery->reading();
  const int16_t w = 22, h = 11, x = rightX - w - 2;
  tft.drawRoundRect(x, y, w, h, 2, kMuted);
  tft.fillRect(x + w, y + 3, 2, h - 6, kMuted);
  if (r == nullptr || !r->valid) {
    tft.setTextColor(kMuted, kSurface);
    tft.drawCentreString("?", x + w / 2, y + 2, 1);
    return;
  }
  const uint16_t color = r->percent <= 15 ? kBad : (r->percent <= 30 ? kWarning : kGood);
  const int16_t fill = (w - 4) * r->percent / 100;
  if (fill > 0) tft.fillRect(x + 2, y + 2, fill, h - 4, color);
  char text[6];
  snprintf(text, sizeof(text), "%u%%", r->percent);
  tft.setTextColor(r->usbPower ? kAccent : kMuted, kSurface);
  tft.drawRightString(text, x - 4, y + 2, 1);
}

void HomeScreen::drawHeader(const char* title, const char* detail) {
  TFT_eSPI& tft = canvas();
  tft.fillScreen(kBackground);
  tft.fillRect(0, 0, tft.width(), kHeaderHeight, kSurface);
  tft.setTextColor(kText, kSurface);
  tft.drawString(title, 10, 7, 2);
  drawBatteryBadge(tft.width() - 6, 9);
  tft.setTextColor(kMuted, kSurface);
  tft.drawRightString(detail, tft.width() - 64, 10, 1);
}

void HomeScreen::drawFooter(const char* text) {
  TFT_eSPI& tft = canvas();
  tft.fillRect(0, tft.height() - kFooterHeight, tft.width(), kFooterHeight, kSurface);
  tft.setTextColor(kMuted, kSurface);
  tft.drawCentreString(text, tft.width() / 2, tft.height() - 15, 1);
}

void HomeScreen::drawStatusDot(int16_t x, int16_t y, bool active) {
  canvas().fillCircle(x, y, 4, active ? kGood : kBad);
}

void HomeScreen::drawLauncher() {
  TFT_eSPI& tft = canvas();
  const WiFiService* wifi = services_.wifi;
  drawHeader("T-Embed AI", wifi != nullptr && wifi->connected() ? "Wi-Fi" : "offline");
  for (uint8_t index = 0; index < kEntryCount; ++index) {
    const int16_t y = 34 + index * 22;
    const bool isSelected = index == selected_;
    if (isSelected) {
      tft.fillRoundRect(8, y - 2, tft.width() - 16, 19, 4, kAccent);
    }
    tft.setTextColor(isSelected ? kBackground : kText, isSelected ? kAccent : kBackground);
    tft.drawString(kEntries[index].name, 18, y, 2);
  }
  drawFooter("Gire: navegar | Pressione: abrir");
}

void HomeScreen::drawSystem() {
  TFT_eSPI& tft = canvas();
  drawHeader("Sistema", "status real");
  char line[54];
  snprintf(line, sizeof(line), "Heap livre: %u KB", ESP.getFreeHeap() / 1024);
  tft.setTextColor(kText, kBackground);
  tft.drawString(line, 12, 40, 2);
  snprintf(line, sizeof(line), "PSRAM livre: %u KB",
           heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
  tft.drawString(line, 12, 62, 2);
  snprintf(line, sizeof(line), "Ligado ha %lu min", millis() / 60000UL);
  tft.drawString(line, 12, 84, 2);
  tft.setTextColor(kMuted, kBackground);
  tft.drawString("ESP32-S3 | 16 MB flash | OPI PSRAM", 12, 112, 1);
  tft.drawString("Console USB: 115200 baud, digite 'help'", 12, 126, 1);
  drawFooter("Botao usuario: voltar | longo: inicio");
}

void HomeScreen::drawStorage() {
  TFT_eSPI& tft = canvas();
  drawHeader("Arquivos", "microSD");
  const Storage* storage = services_.storage;
  const bool mounted = storage != nullptr && storage->isMounted();
  drawStatusDot(15, 48, mounted);
  tft.setTextColor(kText, kBackground);
  tft.drawString(mounted ? "Cartao montado" : "Cartao indisponivel", 27, 40, 2);
  if (mounted) {
    char line[50];
    const uint64_t totalMb = storage->totalBytes() / (1024ULL * 1024ULL);
    const uint64_t usedMb = storage->usedBytes() / (1024ULL * 1024ULL);
    snprintf(line, sizeof(line), "Uso: %llu / %llu MB", usedMb, totalMb);
    tft.drawString(line, 12, 69, 2);
    tft.setTextColor(kMuted, kBackground);
    tft.drawString("/T-EMBED-AI e subpastas criadas", 12, 104, 1);
  } else {
    tft.setTextColor(kWarning, kBackground);
    tft.drawString(storage == nullptr ? "servico nao iniciado" : storage->lastError(), 12, 83, 1);
    tft.setTextColor(kMuted, kBackground);
    tft.drawString("Insira um cartao e reinicie para montar", 12, 105, 1);
  }
  drawFooter("Botao usuario: voltar | longo: inicio");
}

void HomeScreen::drawNetwork() {
  TFT_eSPI& tft = canvas();
  WiFiService* wifi = services_.wifi;
  drawHeader("Rede", "Wi-Fi");
  if (wifi == nullptr) {
    drawFooter("Botao usuario: voltar");
    return;
  }

  const bool online = wifi->connected();
  drawStatusDot(15, 41, online);
  tft.setTextColor(kText, kBackground);
  char line[64];
  if (online) {
    snprintf(line, sizeof(line), "%s: %.22s", wifi->stateLabel(), wifi->currentSsid());
  } else {
    snprintf(line, sizeof(line), "%s", wifi->stateLabel());
  }
  tft.drawString(line, 27, 33, 2);

  tft.setTextColor(kMuted, kBackground);
  if (online) {
    snprintf(line, sizeof(line), "IP %s | %ld dBm", wifi->ipAddress().c_str(),
             static_cast<long>(wifi->rssi()));
  } else if (!wifi->configured()) {
    snprintf(line, sizeof(line), "Sem rede salva: Web Flasher > Configurar Wi-Fi");
  } else {
    snprintf(line, sizeof(line), "%u rede(s) salva(s); reconexao automatica",
             wifi->knownCount());
  }
  tft.drawString(line, 12, 53, 1);

  const uint8_t count = wifi->scanCount();
  if (count == 0) {
    tft.drawString(wifi->state() == WiFiService::State::kScanning ? "Procurando redes..."
                                                                    : "Pressione para buscar redes",
                   12, 80, 2);
  } else {
    if (networkScroll_ + kNetworkRows > count) {
      networkScroll_ = count > kNetworkRows ? count - kNetworkRows : 0;
    }
    for (uint8_t row = 0; row < kNetworkRows && networkScroll_ + row < count; ++row) {
      const WiFiService::ScanResult& result = wifi->scanResult(networkScroll_ + row);
      const int16_t y = 68 + row * 19;
      const bool current = online && strcmp(result.ssid, wifi->currentSsid()) == 0;
      tft.setTextColor(current ? kGood : (result.known ? kAccent : kText), kBackground);
      snprintf(line, sizeof(line), "%.24s%s", result.ssid, result.secure ? "" : " (aberta)");
      tft.drawString(line, 12, y, 2);
      const uint8_t bars = signalBars(result.rssi);
      for (uint8_t b = 0; b < 4; ++b) {
        const int16_t barHeight = 3 + b * 3;
        tft.fillRect(tft.width() - 34 + b * 6, y + 13 - barHeight, 4, barHeight,
                     b < bars ? kText : kSurface);
      }
    }
    if (count > kNetworkRows) {
      snprintf(line, sizeof(line), "%u-%u/%u", networkScroll_ + 1,
               min<uint8_t>(networkScroll_ + kNetworkRows, count), count);
      tft.setTextColor(kMuted, kBackground);
      tft.drawRightString(line, tft.width() - 8, 55, 1);
    }
  }
  drawFooter("Pressione: buscar | Gire: rolar | Botao: voltar");
}

void HomeScreen::drawBattery() {
  TFT_eSPI& tft = canvas();
  drawHeader("Bateria", "BQ27220");
  const Battery::Reading* r = services_.battery == nullptr ? nullptr : &services_.battery->reading();
  if (r == nullptr || !r->gaugePresent || !r->valid) {
    drawStatusDot(15, 48, false);
    tft.setTextColor(kText, kBackground);
    tft.drawString(r != nullptr && r->gaugePresent ? "Leitura falhou" : "Medidor nao detectado",
                   27, 40, 2);
    tft.setTextColor(kMuted, kBackground);
    tft.drawString("Verifique o painel Hardware (I2C 0x55)", 12, 70, 1);
    drawFooter("Botao usuario: voltar | longo: inicio");
    return;
  }

  char line[48];
  const uint16_t color = r->percent <= 15 ? kBad : (r->percent <= 30 ? kWarning : kGood);
  snprintf(line, sizeof(line), "%u%%", r->percent);
  tft.setTextColor(kText, kBackground);
  tft.drawString(line, 12, 36, 4);
  // Gauge bar.
  const int16_t barX = 96, barY = 42, barW = tft.width() - barX - 14, barH = 14;
  tft.drawRoundRect(barX, barY, barW, barH, 3, kMuted);
  tft.fillRoundRect(barX + 2, barY + 2, (barW - 4) * r->percent / 100, barH - 4, 2, color);

  tft.setTextColor(kText, kBackground);
  snprintf(line, sizeof(line), "%.2f V  %+d mA", r->millivolts / 1000.0f, r->milliamps);
  tft.drawString(line, 12, 70, 2);
  snprintf(line, sizeof(line), "%.1f C", r->temperatureC);
  tft.drawRightString(line, tft.width() - 12, 70, 2);

  tft.setTextColor(r->usbPower ? kAccent : kMuted, kBackground);
  snprintf(line, sizeof(line), "%s | USB %s", Battery::chargeLabel(r->charge),
           r->usbPower ? "conectado" : "ausente");
  tft.drawString(line, 12, 92, 2);

  tft.setTextColor(kMuted, kBackground);
  snprintf(line, sizeof(line), "%u / %u mAh | saude %u%%", r->remainingMah, r->fullMah,
           r->healthPercent);
  tft.drawString(line, 12, 115, 1);
  if (r->milliamps < 0 && r->minutesToEmpty != Battery::kNotAvailable) {
    snprintf(line, sizeof(line), "Autonomia estimada: %uh%02u", r->minutesToEmpty / 60,
             r->minutesToEmpty % 60);
  } else if (r->milliamps > 0 && r->minutesToFull != Battery::kNotAvailable) {
    snprintf(line, sizeof(line), "Carga completa em: %uh%02u", r->minutesToFull / 60,
             r->minutesToFull % 60);
  } else {
    snprintf(line, sizeof(line), "Estimativa indisponivel");
  }
  tft.drawString(line, 12, 129, 1);
  drawFooter("Botao usuario: voltar | longo: inicio");
}

void HomeScreen::drawHardware() {
  TFT_eSPI& tft = canvas();
  drawHeader("Hardware", "sondagem I2C");
  const I2cDiagnostics empty{};
  const I2cDiagnostics& i2c =
      services_.diagnostics == nullptr ? empty : services_.diagnostics->i2c();

  const struct {
    const char* name;
    bool detected;
  } entries[] = {{"PN532 (0x24)", i2c.pn532}, {"BQ27220 (0x55)", i2c.bq27220},
                 {"BQ25896 (0x6B)", i2c.bq25896}};
  for (uint8_t index = 0; index < 3; ++index) {
    const int16_t y = 40 + index * 24;
    drawStatusDot(16, y + 7, entries[index].detected);
    tft.setTextColor(kText, kBackground);
    tft.drawString(entries[index].name, 28, y, 2);
  }
  char line[30];
  snprintf(line, sizeof(line), "%u dispositivo(s) I2C", i2c.deviceCount);
  tft.setTextColor(kMuted, kBackground);
  tft.drawString(line, 12, 118, 1);
  drawFooter("Botao usuario: voltar | longo: inicio");
}

void HomeScreen::handle(const InputEvent& event) {
  if (page_ == Page::kLauncher) {
    if (event.type == InputEventType::kRotateClockwise) {
      selected_ = (selected_ + 1) % kEntryCount;
    } else if (event.type == InputEventType::kRotateCounterClockwise) {
      selected_ = (selected_ + kEntryCount - 1) % kEntryCount;
    } else if (event.type == InputEventType::kPrimaryClick) {
      page_ = kEntries[selected_].page;
      networkScroll_ = 0;
      if (page_ == Page::kNetwork && services_.wifi != nullptr &&
          services_.wifi->scanCount() == 0) {
        services_.wifi->requestScan();
      }
    } else {
      return;
    }
    refresh();
    return;
  }

  if (page_ == Page::kNetwork && services_.wifi != nullptr) {
    if (event.type == InputEventType::kPrimaryClick) {
      services_.wifi->requestScan();
      refresh();
      return;
    }
    if (event.type == InputEventType::kRotateClockwise) {
      if (networkScroll_ + kNetworkRows < services_.wifi->scanCount()) ++networkScroll_;
      refresh();
      return;
    }
    if (event.type == InputEventType::kRotateCounterClockwise) {
      if (networkScroll_ > 0) --networkScroll_;
      refresh();
      return;
    }
  }

  if (event.type == InputEventType::kBackClick ||
      event.type == InputEventType::kPrimaryLongPress ||
      event.type == InputEventType::kBackLongPress) {
    page_ = Page::kLauncher;
    refresh();
  }
}

void HomeScreen::refresh() {
  if (display_ == nullptr) {
    return;
  }
  switch (page_) {
    case Page::kLauncher:
      drawLauncher();
      break;
    case Page::kSystem:
      drawSystem();
      break;
    case Page::kStorage:
      drawStorage();
      break;
    case Page::kNetwork:
      drawNetwork();
      break;
    case Page::kBattery:
      drawBattery();
      break;
    case Page::kHardware:
      drawHardware();
      break;
  }
  present();
}
