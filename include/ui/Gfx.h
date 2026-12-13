#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "ui/Theme.h"

enum class Font : uint8_t { kSmall, kBody, kTitle, kMono, kBold, kClock };
constexpr uint8_t kFontCount = 6;

enum class Icon : uint8_t {
  kChat,
  kTerminal,
  kFolder,
  kEditor,
  kUsb,
  kCode,
  kLab,
  kSettings,
  kSystem,
  kWifi,
  kKeyboard,
  kAi,
  kBattery,
  kSd,
  kMic,
  kSend,
  kCheck,
  kCross,
  kChevronRight,
  kChevronLeft,
  kPlus,
  kTrash,
  kPlay,
  kInfo,
};

// Frame compositor.  Every screen is drawn into a 320x170 PSRAM sprite with
// anti-aliased smooth fonts and pushed to the panel in one transfer, so
// nothing ever flickers.  A second sprite keeps a snapshot of the previous
// frame for app transitions.
class Gfx {
 public:
  bool begin(TFT_eSPI& tft);
  bool ready() const;
  TFT_eSprite& canvas();

  // Text (UTF-8).  `y` is the top of the line box.
  void setFont(Font font);
  int16_t lineHeight(Font font);
  int16_t textWidth(const char* text, Font font);
  void text(const char* text, int16_t x, int16_t y, Font font, uint16_t color,
            uint8_t datum = TL_DATUM);
  // Draws `text`, cutting it with "…" so it fits in `maxWidth`.
  void textFit(const char* text, int16_t x, int16_t y, int16_t maxWidth, Font font,
               uint16_t color, uint8_t datum = TL_DATUM);
  // Copies into `out` the longest prefix of `text` (whole UTF-8 characters)
  // whose width fits `maxWidth`, breaking at a space when possible.  Returns
  // the number of bytes consumed from `text` (including a trailing space).
  size_t wrapLine(const char* text, Font font, int16_t maxWidth, char* out, size_t outSize);

  // Fast metrics read straight from the font tables: no font switch, safe to
  // call from layout code on long texts.  Matches what drawString() advances.
  bool hasGlyph(Font font, uint32_t codepoint);
  int16_t advance(Font font, uint32_t codepoint);
  int16_t measure(const char* text, size_t length, Font font);
  int16_t height(Font font);  // line box height (cached fontHeight())
  // Draws `length` bytes of `text` (top-left at x, y).
  void textN(const char* text, size_t length, int16_t x, int16_t y, Font font, uint16_t color);

  // Shapes.
  void card(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t fill, uint16_t border,
            int16_t radius = theme::kRadius);
  void pill(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t fill);
  void icon(Icon icon, int16_t cx, int16_t cy, int16_t size, uint16_t color, uint16_t bg);
  void spinner(int16_t cx, int16_t cy, int16_t radius, uint16_t color, uint16_t bg);
  void progress(int16_t x, int16_t y, int16_t w, int16_t h, float value, uint16_t fill,
                uint16_t track);
  void scrollbar(int16_t x, int16_t y, int16_t h, int32_t contentHeight, int32_t viewHeight,
                 int32_t offset);

  // Frame output.
  void snapshot();                       // keep the current frame for a transition
  void present();                        // push the whole frame
  void presentSlide(int16_t offset, bool forward);  // transition frame, 0..width

 private:
  TFT_eSPI* tft_{nullptr};
  TFT_eSprite* frame_{nullptr};
  TFT_eSprite* previous_{nullptr};
  int8_t loaded_{-1};
};

// Small helpers shared by apps.
namespace ease {
float outCubic(float t);
float inOutCubic(float t);
// Progress 0..1 of an animation that started at `startMs` and lasts `durationMs`.
float progress(uint32_t startMs, uint16_t durationMs);
}  // namespace ease

namespace utf8 {
// Number of bytes of the UTF-8 sequence starting with `lead`.
uint8_t length(uint8_t lead);
// Decodes the character at `text[index]` and advances `index` past it.
// Malformed bytes decode as U+FFFD and advance by one byte.
uint32_t decode(const char* text, size_t length, size_t& index);
// Appends the UTF-8 encoding of `codepoint` to `out` (up to 4 bytes); returns the byte count.
uint8_t encode(uint32_t codepoint, char* out);
// Index of the start of the character before `index`.
size_t previous(const char* text, size_t index);
size_t count(const char* text);
}  // namespace utf8
