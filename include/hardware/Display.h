#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

class Display {
 public:
  void begin();
  // Boot screen lines under the title (row 0..2).  Built-in font: ASCII only.
  void bootText(uint8_t row, const char* text, uint16_t color);
  void setBacklight(uint8_t level);
  TFT_eSPI& tft();
  // The SPIClass TFT_eSPI owns (HSPI); shared with the MicroSD.
  SPIClass& spi();
  uint8_t backlight() const;
  // Panel options from Settings: flip the inversion default and/or the
  // red/blue order (for panels that differ from LilyGo's reference).
  void applyPanelOptions(bool invertColors, bool swapRedBlue);

 private:
  TFT_eSPI tft_;
  uint8_t brightness_{0};
};
