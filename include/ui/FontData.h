#pragma once

#include <stdint.h>

// Interface fonts: 8-bit alpha glyphs rendered on a computer by
// tools/gen_fonts.py (include/ui/fonts/*.h) and blended by Canvas.
struct FontGlyph {
  uint32_t offset;   // into FontData::alpha
  uint16_t code;     // Unicode, basic multilingual plane
  uint8_t width;
  uint8_t height;
  int8_t dx;         // from the pen position
  int8_t dy;         // from the top of the line box
  uint8_t advance;
};

struct FontData {
  const FontGlyph* glyphs;  // sorted by code
  const uint8_t* alpha;
  uint16_t count;
  uint8_t baseline;  // from the top of the line box
  uint8_t height;    // line box
  uint8_t space;     // advance of ' '
};
