// Display test image (PlatformIO env "display_test", built only there).
//
// The smallest program that lights the T-Embed CC1101 Plus screen, written
// to follow LilyGo's factory sequence step by step: shared rail (GPIO 15) on,
// every SPI chip select high, panel through TFT_eSPI on HSPI, backlight on.
// Nothing else runs: no settings, no card, no Wi-Fi.  If this image shows
// colours and the T-Embed AI image does not, the problem is in the firmware;
// if this one stays dark too, it is in how the board was flashed.
//
// The eight LEDs follow the screen colour, so a dark screen with LEDs
// cycling still proves the program runs.  The serial port (115200) prints
// one line per second.
#include <Arduino.h>
#include <FastLED.h>
#include <TFT_eSPI.h>
#include <esp_heap_caps.h>

#include "BoardPins.h"

int tftSpiHz = 40000000;  // panel clock (TftSetup.h)

namespace {
TFT_eSPI tft;
CRGB leds[pins::kRgbCount];

struct Step {
  uint16_t screen;
  CRGB led;
  const char* name;
};
const Step kSteps[] = {
    {TFT_RED, CRGB(40, 0, 0), "VERMELHO"},
    {TFT_GREEN, CRGB(0, 40, 0), "VERDE"},
    {TFT_BLUE, CRGB(0, 0, 40), "AZUL"},
    {TFT_WHITE, CRGB(25, 25, 25), "BRANCO"},
};
constexpr size_t kStepCount = sizeof(kSteps) / sizeof(kSteps[0]);

void drawStep(size_t index, uint32_t seconds) {
  const Step& step = kSteps[index % kStepCount];
  tft.fillScreen(step.screen);
  const uint16_t text = step.screen == TFT_WHITE || step.screen == TFT_GREEN ? TFT_BLACK : TFT_WHITE;
  tft.setTextColor(text, step.screen);
  tft.drawCentreString("T-Embed AI", tft.width() / 2, 22, 4);
  tft.drawCentreString("Teste de tela", tft.width() / 2, 56, 4);
  tft.drawCentreString(step.name, tft.width() / 2, 96, 2);
  char line[40];
  snprintf(line, sizeof(line), "%lu s ligado", static_cast<unsigned long>(seconds));
  tft.drawCentreString(line, tft.width() / 2, 122, 2);
  fill_solid(leds, pins::kRgbCount, step.led);
  FastLED.show();
}
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(20);

  // Same order as LilyGo's factory firmware.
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

  FastLED.addLeds<WS2812B, pins::kRgbData, GRB>(leds, pins::kRgbCount);
  FastLED.setBrightness(60);
  fill_solid(leds, pins::kRgbCount, CRGB(0, 0, 40));
  FastLED.show();

  tft.init();
  tft.setRotation(3);
  drawStep(0, 0);
  digitalWrite(pins::kBacklight, HIGH);

  Serial.printf("\nTeste de tela T-Embed AI v%s\n", T_EMBED_AI_VERSION);
  Serial.printf("Tela: ST7789 %dx%d por HSPI; luz de fundo ligada (GPIO %d)\n", tft.width(), tft.height(),
                static_cast<int>(pins::kBacklight));
  Serial.printf("PSRAM: %s, %u KB livres\n", psramFound() ? "encontrada" : "ausente",
                heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
}

void loop() {
  static uint32_t last = 0;
  static size_t index = 0;
  const uint32_t now = millis();
  if (now - last < 1500) {
    delay(10);
    return;
  }
  last = now;
  ++index;
  drawStep(index, now / 1000);
  Serial.printf("Teste de tela: %lu s, cor %s\n", static_cast<unsigned long>(now / 1000),
                kSteps[index % kStepCount].name);
}
