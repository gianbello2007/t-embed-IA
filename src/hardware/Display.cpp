#include "hardware/Display.h"

#include "BoardPins.h"

// Read by TFT_eSPI at the start of every transaction (TftSetup.h).
int tftSpiHz = 40000000;

void Display::setFastBus(bool fast) {
  tftSpiHz = fast ? 80000000 : 40000000;
}

void Display::begin() {
  pinMode(pins::kBacklight, OUTPUT);
  digitalWrite(pins::kBacklight, LOW);

  tft_.init();
  tft_.setRotation(3);
  tft_.fillScreen(TFT_BLACK);
  // Immediate, dependency-free proof of life: System calls this before any
  // other subsystem, so the boot steps below the title (bootText) show where
  // a start stops.
  tft_.setTextColor(TFT_WHITE, TFT_BLACK);
  tft_.drawCentreString("T-Embed AI", tft_.width() / 2, tft_.height() / 2 - 40, 4);
  setBacklight(16);
  Serial.printf("Display: ST7789 %dx%d iniciado (HSPI)\n", tft_.width(), tft_.height());
}

void Display::bootText(uint8_t row, const char* text, uint16_t color) {
  if (row > 2) return;
  const int16_t y = tft_.height() / 2 - 4 + row * 22;
  tft_.fillRect(0, y, tft_.width(), 18, TFT_BLACK);
  tft_.setTextColor(color, TFT_BLACK);
  tft_.drawCentreString(text, tft_.width() / 2, y, 2);
}

void Display::setBacklight(uint8_t level) {
  if (level > 16) {
    level = 16;
  }
  if (brightness_ == level) {
    return;
  }

  // AW9364 one-wire dimming (not PWM): holding the pin low for >2.5 ms shuts
  // the driver down; the first rising edge afterwards turns it on at full
  // brightness (16/16) and every further low-high pulse steps it down by one.
  // The bounded 3 ms reset belongs to setup, never to the animation path.
  digitalWrite(pins::kBacklight, LOW);
  delayMicroseconds(3000);
  brightness_ = level;
  if (level == 0) {
    return;
  }
  digitalWrite(pins::kBacklight, HIGH);
  delayMicroseconds(30);
  for (uint8_t step = 0; step < 16 - level; ++step) {
    digitalWrite(pins::kBacklight, LOW);
    delayMicroseconds(2);
    digitalWrite(pins::kBacklight, HIGH);
    delayMicroseconds(2);
  }
}

TFT_eSPI& Display::tft() {
  return tft_;
}

SPIClass& Display::spi() {
  return TFT_eSPI::getSPIinstance();
}

uint8_t Display::backlight() const {
  return brightness_;
}

void Display::applyPanelOptions(bool invertColors, bool swapRedBlue) {
  // TftSetup.h enables inversion (ST7789 INVON, 0x21); the option flips it
  // to INVOFF (0x20).  Raw commands avoid TFT_eSPI's per-driver remapping.
  tft_.writecommand(invertColors ? 0x20 : 0x21);
  // Rotation 3 on the ST7789: MADCTL = MV | MY (0xA0) plus the colour-order
  // bit (0x08 = BGR, what this panel needs; see TftSetup.h).
  tft_.writecommand(0x36);
  tft_.writedata(0xA0 | (swapRedBlue ? 0x00 : 0x08));
}
