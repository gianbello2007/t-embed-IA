// A panel in memory: what Gfx pushes ends up in `panel` (RGB565, as sent).
#pragma once
#include <Arduino.h>
#include <SPI.h>
#define TL_DATUM 0
#define TC_DATUM 1
#define TR_DATUM 2
#define ML_DATUM 3
#define MC_DATUM 4
#define TFT_BLACK 0x0000
#define TFT_WHITE 0xFFFF
#define TFT_RED 0xF800
#define TFT_GREEN 0x07E0
#define TFT_BLUE 0x001F
#define TFT_YELLOW 0xFFE0

class TFT_eSPI {
 public:
  static constexpr int kWidth = 320;
  static constexpr int kHeight = 170;
  void startWrite() { ++transactions; }
  void endWrite() {}
  void setAddrWindow(int32_t x, int32_t y, int32_t w, int32_t h) {
    x_ = x;
    y_ = y;
    w_ = w;
    h_ = h;
    at_ = 0;
  }
  void pushPixels(const void* data, uint32_t count) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    pixels += count;
    for (uint32_t i = 0; i < count; ++i, ++at_) {
      const int32_t x = x_ + static_cast<int32_t>(at_ % w_);
      const int32_t y = y_ + static_cast<int32_t>(at_ / w_);
      if (x < 0 || y < 0 || x >= kWidth || y >= kHeight || y >= y_ + h_) abort();  // outside the window
      panel[y][x] = static_cast<uint16_t>(bytes[i * 2] << 8 | bytes[i * 2 + 1]);
    }
  }

  uint16_t panel[kHeight][kWidth]{};
  uint32_t pixels{0};  // pushed since the last reset, to measure frames
  uint32_t transactions{0};

 private:
  int32_t x_{0}, y_{0}, w_{1}, h_{1};
  uint32_t at_{0};
};
