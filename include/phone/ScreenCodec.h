#pragma once

#include <stddef.h>
#include <stdint.h>

// Lossless compression of the interface for the phone (docs/PHONE_APP.md).
//
// A frame is coded against the previous one, pixel by pixel from the top
// left, as runs: pixels that did not change, that repeat the one before or
// that repeat the row above; the rest are colours, from a table of 64 seen
// before or in full.  Interface screens have flat areas and few colours: a
// letter typed takes about 300 bytes and a whole new screen 7 KB, of 106
// (measured on the frames of tests/sim).
// Pixels are RGB565 with the high byte first, as in ui/Canvas.  Pure logic;
// the decoder here is the reference for the one of the app (ScreenCodec.kt).
namespace screencodec {

// 0x00..0x3F  n+1 pixels as in the previous frame
// 0x40..0x7F  n+1 pixels like the one before
// 0x80..0xBF  colour n of the table
// 0xC0..0xDF  n+1 pixels like the ones in the row above
// 0xE0 u16    as 0x00, long; 0xE1 u16: as 0x40; 0xE2 u16: as 0xC0 (little endian)
// 0xE3 hi lo  a colour, which enters the table
constexpr uint8_t kSkip = 0x00;
constexpr uint8_t kRun = 0x40;
constexpr uint8_t kTable = 0x80;
constexpr uint8_t kUp = 0xC0;
constexpr uint8_t kLongSkip = 0xE0;
constexpr uint8_t kLongRun = 0xE1;
constexpr uint8_t kLongUp = 0xE2;
constexpr uint8_t kColor = 0xE3;

// Worst case: every pixel in full.
constexpr size_t bound(size_t pixels) { return pixels * 3; }

// Codes `now` against `before` (nullptr: a black screen).  `out` holds
// bound(width * height) bytes.  0: nothing changed.
size_t encode(const uint16_t* before, const uint16_t* now, int width, int height, uint8_t* out);

// Turns `screen` from the previous frame into the coded one.  False when the
// data is damaged (the screen is then not to be trusted).
bool decode(const uint8_t* data, size_t length, uint16_t* screen, int width, int height);

}  // namespace screencodec
