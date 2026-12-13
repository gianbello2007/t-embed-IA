#pragma once
#include <Arduino.h>
#include <string>
#include <vector>
#include "ui/Theme.h"
enum class Font : uint8_t { kSmall, kBody, kTitle, kMono, kBold, kClock };
struct TFT_eSprite {
  int fills = 0;
  void fillRect(int, int, int, int, uint32_t) { ++fills; }
  void drawFastHLine(int, int, int, uint32_t) {}
  void fillSmoothRoundRect(int, int, int, int, int, uint32_t, uint32_t = 0x00FFFFFF) { ++fills; }
};
namespace utf8 {
uint32_t decode(const char* text, size_t length, size_t& index);
uint8_t encode(uint32_t code, char* out);
}
struct DrawCall { std::string text; int x, y; Font font; uint16_t color; };
class Gfx {
 public:
  TFT_eSprite sprite;
  std::vector<DrawCall> calls;
  TFT_eSprite& canvas() { return sprite; }
  bool hasGlyph(Font f, uint32_t cp) {
    if (cp == 0x2705 || cp == 0x1F600 || (cp >= 0x2500 && cp < 0x2580 && f != Font::kMono)) return false;
    return cp < 0x2600 || (cp >= 0x2190 && cp < 0x2400);
  }
  int16_t advance(Font f, uint32_t cp) { return f == Font::kMono ? 8 : (cp == ' ' ? 4 : 7); }
  int16_t measure(const char* t, size_t n, Font f) { int w = 0; size_t i = 0; while (i < n) w += advance(f, utf8::decode(t, n, i)); return w; }
  int16_t height(Font f) { return f == Font::kMono ? 15 : 18; }
  void textN(const char* t, size_t n, int16_t x, int16_t y, Font f, uint16_t color) { calls.push_back({std::string(t, n), x, y, f, color}); }
};
