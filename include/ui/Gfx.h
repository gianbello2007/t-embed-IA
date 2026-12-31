#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "ui/Canvas.h"
#include "ui/Theme.h"

// kSmall, kBody, kBold: Inter.  kHeading, kTitle, kDisplay, kClock (digits
// only): Source Serif 4.  kMono: DejaVu Sans Mono.
enum class Font : uint8_t { kSmall, kBody, kTitle, kMono, kBold, kClock, kHeading, kDisplay };
constexpr uint8_t kFontCount = 8;

// Same order as ICONS in tools/gen_icons.mjs; add new ones at the end of both.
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
  kWifiOff,
  kClock,
  kDisplay,
  kLight,
  kDial,
  kFile,
  kImage,
  kSearch,
  kKey,
  kModel,
  kSpeaker,
  kNfc,
  kRadio,
  kRemote,
  kChip,
  kRefresh,
  kCopy,
  kAttach,
  kSliders,
  kAlert,
  kPencil,
  kPower,
  kStar,
  kMoon,
  kGlobe,
  kUpload,
  kVoice,
  kStop,
  kGauge,
  kComputer,
  kScissors,
  kPhone,
};
constexpr uint8_t kIconCount = static_cast<uint8_t>(Icon::kPhone) + 1;

// Frame compositor.  Every screen is drawn into a 320x170 canvas in PSRAM; a
// second buffer mirrors what the panel shows, so present() sends only the
// rows and columns that changed (a list step or a blinking cursor takes a few
// milliseconds instead of a whole frame) and transitions can slide the old
// screen out without redrawing it.
class Gfx {
 public:
  bool begin(TFT_eSPI& tft);
  bool ready() const;
  Canvas& canvas();

  // Text (UTF-8).  `y` is the top of the line box.
  int16_t lineHeight(Font font) { return height(font); }
  int16_t height(Font font);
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
  // Draws up to `maxLines` wrapped lines; returns the y below the last one.
  int16_t textBlock(const char* text, int16_t x, int16_t y, int16_t maxWidth, Font font, uint16_t color,
                    uint8_t maxLines, uint8_t datum = TL_DATUM);

  bool hasGlyph(Font font, uint32_t codepoint);
  int16_t advance(Font font, uint32_t codepoint);
  int16_t measure(const char* text, size_t length, Font font);
  // Draws `length` bytes of `text` (top-left at x, y).
  void textN(const char* text, size_t length, int16_t x, int16_t y, Font font, uint16_t color);

  // Shapes.
  void card(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t fill, uint16_t border,
            int16_t radius = theme::kRadius);
  void pill(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t fill);
  // Centred on (cx, cy); `size` picks the nearest of the drawn sizes
  // (12, 14, 16, 20, 24, 32).
  void icon(Icon icon, int16_t cx, int16_t cy, int16_t size, uint16_t color, uint16_t = 0);
  void spinner(int16_t cx, int16_t cy, int16_t radius, uint16_t color, uint16_t = 0);
  // Claude's "thinking" star: rays that breathe while it turns.
  void spark(float cx, float cy, float radius, uint16_t color, bool moving = true);
  void progress(int16_t x, int16_t y, int16_t w, int16_t h, float value, uint16_t fill,
                uint16_t track);
  void scrollbar(int16_t x, int16_t y, int16_t h, int32_t contentHeight, int32_t viewHeight,
                 int32_t offset);

  // Shared pieces, so every app looks the same.
  // Card at the top of a screen: icon, title, one line of detail.
  static constexpr int16_t kHeaderCardHeight = 38;
  void headerCard(int16_t y, Icon icon, const char* title, const char* detail, uint16_t accent = theme::kAccent,
                  uint16_t detailColor = theme::kTextMuted, int16_t reservedRight = 0);
  // Rounded label; returns its width.  Right-aligned with TR_DATUM.
  int16_t badge(const char* text, int16_t x, int16_t y, uint16_t fill, uint16_t ink, uint8_t datum = TL_DATUM);
  // Controls at the bottom of a screen: "clique: abrir · botão: voltar".
  // The control names are drawn as keys.
  void hint(const char* text, int16_t y = theme::kHeight - theme::kHintHeight, uint8_t datum = TC_DATUM,
            int16_t x = theme::kWidth / 2, int16_t maxWidth = theme::kWidth - 16);

  // Frame output.
  void present();  // push what changed since the last frame
  void invalidatePanel() { shownValid_ = false; }  // the next present() pushes everything
  // Transition frame, `offset` 0..width: the deeper screen slides over the
  // other one, which moves a third as fast.  Rows above `top` do not move.
  // The first frame of a transition uses the last presented frame as the old
  // screen; call present() after the last one.
  void presentSlide(int16_t offset, bool forward, int16_t top);
  // Grows with every frame that changed something: who mirrors the screen
  // (phone/PhoneService) compares it to know when to look again.
  uint32_t changes() const { return changes_; }
  bool canSlide() const { return shown_.width() > 0 && shownValid_; }

 private:
  int16_t hintWidth(const char* text, bool draw, int16_t x, int16_t y);
  void pushRect(int16_t x, int16_t y, int16_t w, int16_t h);

  TFT_eSPI* tft_{nullptr};
  Canvas frame_;
  Canvas shown_;  // what the panel shows
  bool shownValid_{false};
  uint32_t changes_{0};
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
