#pragma once

#include <Arduino.h>

// T-Embed AI visual identity, in the spirit of Claude's dark theme: warm
// charcoal surfaces, cream text, terracotta as the only accent, serif titles.
// Every colour of the interface comes from here.
namespace theme {

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// Surfaces, from back to front.  RGB565 keeps 5 or 6 bits per channel, so
// each value is chosen to stay warm (red a step above blue) after rounding.
constexpr uint16_t kBackground = rgb(0x20, 0x1C, 0x18);
constexpr uint16_t kSurface = rgb(0x30, 0x2C, 0x28);
constexpr uint16_t kSurfaceHigh = rgb(0x40, 0x3C, 0x38);
constexpr uint16_t kBorder = rgb(0x48, 0x44, 0x40);

// Text.
constexpr uint16_t kText = rgb(0xFA, 0xF9, 0xF5);
constexpr uint16_t kTextMuted = rgb(0xB0, 0xAE, 0xA5);
constexpr uint16_t kTextFaint = rgb(0x88, 0x84, 0x7B);

// Accent (terracotta) and states.
constexpr uint16_t kAccent = rgb(0xD9, 0x77, 0x57);
constexpr uint16_t kAccentDim = rgb(0x58, 0x34, 0x28);
constexpr uint16_t kAccentInk = rgb(0xFF, 0xFC, 0xF8);  // text on the accent
constexpr uint16_t kGood = rgb(0x98, 0xB8, 0x70);
constexpr uint16_t kWarning = rgb(0xE8, 0xB8, 0x58);
constexpr uint16_t kError = rgb(0xF0, 0x60, 0x60);
constexpr uint16_t kInfo = rgb(0x78, 0xA8, 0xD8);

// Chat, code and diffs.
constexpr uint16_t kUserBubble = rgb(0x38, 0x34, 0x30);
constexpr uint16_t kCodeBackground = rgb(0x18, 0x14, 0x10);
constexpr uint16_t kErrorText = rgb(0xF8, 0xA0, 0x98);
constexpr uint16_t kErrorBackground = rgb(0x48, 0x20, 0x20);
constexpr uint16_t kGoodText = rgb(0xC0, 0xDC, 0xA0);
constexpr uint16_t kGoodBackground = rgb(0x28, 0x38, 0x20);

// The same accents for the LED ring (0xRRGGBB, more saturated: LEDs wash out).
constexpr uint32_t kLedAccent = 0xD95A20;
constexpr uint32_t kLedListening = 0xE5402B;
constexpr uint32_t kLedInfo = 0x3C78D8;

// Geometry (landscape 320 x 170).
constexpr int16_t kWidth = 320;
constexpr int16_t kHeight = 170;
constexpr int16_t kStatusHeight = 22;
constexpr int16_t kContentTop = kStatusHeight;
constexpr int16_t kContentHeight = kHeight - kStatusHeight;
constexpr int16_t kPadding = 12;
constexpr int16_t kRadius = 9;
constexpr int16_t kHintHeight = 18;  // Gfx::hint() at the bottom of a screen

// Motion.
constexpr uint16_t kTransitionMs = 240;
constexpr uint16_t kSheetMs = 200;
constexpr uint16_t kFrameMs = 16;  // ~60 fps upper bound while animating

}  // namespace theme
