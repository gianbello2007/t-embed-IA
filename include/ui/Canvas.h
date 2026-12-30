#pragma once

#include <Arduino.h>

// 16-bit drawing surface of the interface.
//
// Every screen is composed here and Gfx sends the changed parts to the panel.
// Pixels are stored in the panel's byte order (big-endian RGB565), so a push
// is a plain copy; colours in the API are ordinary RGB565.  Shapes are
// anti-aliased against whatever is already on the canvas.  No hardware access:
// the same code draws the screenshots of tests/sim on a computer.
class Canvas {
 public:
  Canvas() = default;
  Canvas(const Canvas&) = delete;
  Canvas& operator=(const Canvas&) = delete;

  bool create(int16_t width, int16_t height);  // in PSRAM when present
  uint16_t* pixels() { return pixels_; }
  const uint16_t* row(int16_t y) const { return pixels_ + static_cast<int32_t>(y) * width_; }
  int16_t width() const { return width_; }
  int16_t height() const { return height_; }

  // Clip rectangle, in canvas coordinates (drawing keeps absolute
  // coordinates; the last parameter exists for TFT_eSPI compatibility).
  void setViewport(int16_t x, int16_t y, int16_t w, int16_t h, bool = false);
  void resetViewport();

  // Filled and outlined shapes.
  void fillSprite(uint16_t color) { fillRect(0, 0, width_, height_, color); }
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) { fillRect(x, y, w, 1, color); }
  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) { fillRect(x, y, 1, h, color); }
  void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
  void drawPixel(int16_t x, int16_t y, uint16_t color);
  uint16_t readPixel(int16_t x, int16_t y) const;

  // The background arguments of TFT_eSPI are accepted and ignored: edges
  // blend with the canvas.
  void fillSmoothRoundRect(float x, float y, float w, float h, float radius, uint16_t color, uint32_t = 0);
  void fillRoundRect(float x, float y, float w, float h, float radius, uint16_t color) {
    fillSmoothRoundRect(x, y, w, h, radius, color);
  }
  void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t radius, uint16_t color,
                     float stroke = 1.0f);
  void fillSmoothCircle(float cx, float cy, float radius, uint16_t color, uint32_t = 0);
  void fillCircle(float cx, float cy, float radius, uint16_t color) { fillSmoothCircle(cx, cy, radius, color); }
  void drawCircle(float cx, float cy, float radius, uint16_t color, float stroke = 1.2f);
  void drawWideLine(float ax, float ay, float bx, float by, float width, uint16_t color, uint32_t = 0);
  void drawLine(float ax, float ay, float bx, float by, uint16_t color) { drawWideLine(ax, ay, bx, by, 1.2f, color); }
  // Ring segment with rounded ends.  Degrees, clockwise from 6 o'clock.
  void drawSmoothArc(float cx, float cy, float outer, float inner, uint32_t startDeg, uint32_t endDeg,
                     uint16_t color, uint32_t = 0, bool = true);
  void fillTriangle(float ax, float ay, float bx, float by, float qx, float qy, uint16_t color);

  // Translucency.  `alpha` 0..255.
  void blendRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color, uint8_t alpha);
  // Fades `h` rows into `color`: fully at the top row (or at the bottom one).
  void fadeRows(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color, bool solidAtTop);
  // Alpha masks: 8 bits per pixel (glyphs) and 4 bits (icons, high nibble first).
  void mask8(const uint8_t* alpha, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
  void mask4(const uint8_t* alpha, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);

  static uint16_t color565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
  }
  // Mix of two colours: alpha 255 = all `fg`.
  static uint16_t alphaBlend(uint8_t alpha, uint16_t fg, uint16_t bg);

 private:
  static uint16_t swap(uint16_t c) { return static_cast<uint16_t>((c << 8) | (c >> 8)); }
  // Blends `color` over the pixel with a coverage of 0..1.
  void cover(int16_t x, int16_t y, uint16_t color, float coverage);
  bool clip(int16_t& x, int16_t& y, int16_t& w, int16_t& h) const;

  uint16_t* pixels_{nullptr};
  int16_t width_{0};
  int16_t height_{0};
  int16_t clipX0_{0}, clipY0_{0}, clipX1_{0}, clipY1_{0};  // half-open
};
