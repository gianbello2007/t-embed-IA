#pragma once

#include <Arduino.h>

// T-Embed AI visual identity: graphite surfaces, neutral text, one warm accent.
namespace theme {

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// Surfaces, from back to front.
constexpr uint16_t kBackground = rgb(0x0D, 0x0D, 0x0F);
constexpr uint16_t kSurface = rgb(0x18, 0x18, 0x1C);
constexpr uint16_t kSurfaceHigh = rgb(0x24, 0x24, 0x2A);
constexpr uint16_t kBorder = rgb(0x33, 0x33, 0x3A);

// Text.
constexpr uint16_t kText = rgb(0xEC, 0xEC, 0xEE);
constexpr uint16_t kTextMuted = rgb(0x93, 0x93, 0x9C);
constexpr uint16_t kTextFaint = rgb(0x5C, 0x5C, 0x66);

// Accent (warm coral) and states.
constexpr uint16_t kAccent = rgb(0xE8, 0x82, 0x5A);
constexpr uint16_t kAccentDim = rgb(0x5A, 0x34, 0x26);
constexpr uint16_t kAccentInk = rgb(0x1A, 0x0E, 0x09);
constexpr uint16_t kGood = rgb(0x5F, 0xC2, 0x8C);
constexpr uint16_t kWarning = rgb(0xE5, 0xB4, 0x54);
constexpr uint16_t kError = rgb(0xE5, 0x53, 0x4B);
constexpr uint16_t kInfo = rgb(0x6E, 0xA8, 0xE6);

// Chat roles.
constexpr uint16_t kUserBubble = rgb(0x2B, 0x2B, 0x33);
constexpr uint16_t kCodeBackground = rgb(0x14, 0x14, 0x18);

// Geometry (landscape 320 x 170).
constexpr int16_t kWidth = 320;
constexpr int16_t kHeight = 170;
constexpr int16_t kStatusHeight = 18;
constexpr int16_t kContentTop = kStatusHeight;
constexpr int16_t kContentHeight = kHeight - kStatusHeight;
constexpr int16_t kPadding = 10;
constexpr int16_t kRadius = 8;

// Motion.
constexpr uint16_t kTransitionMs = 220;
constexpr uint16_t kHighlightMs = 120;
constexpr uint16_t kFrameMs = 16;  // ~60 fps upper bound while animating

}  // namespace theme
