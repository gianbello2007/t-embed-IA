#include "ui/Gfx.h"
namespace utf8 {
uint32_t decode(const char* text, size_t length, size_t& index) {
  const uint8_t lead = static_cast<uint8_t>(text[index]);
  if (lead < 0x80) { ++index; return lead; }
  uint8_t extra = 0; uint32_t code = 0;
  if ((lead & 0xE0) == 0xC0) { extra = 1; code = lead & 0x1F; }
  else if ((lead & 0xF0) == 0xE0) { extra = 2; code = lead & 0x0F; }
  else if ((lead & 0xF8) == 0xF0) { extra = 3; code = lead & 0x07; }
  else { ++index; return 0xFFFD; }
  if (index + extra >= length) { ++index; return 0xFFFD; }
  for (uint8_t i = 1; i <= extra; ++i) { const uint8_t next = static_cast<uint8_t>(text[index + i]); if ((next & 0xC0) != 0x80) { ++index; return 0xFFFD; } code = (code << 6) | (next & 0x3F); }
  index += extra + 1; return code;
}
uint8_t encode(uint32_t code, char* out) {
  if (code < 0x80) { out[0] = code; return 1; }
  if (code < 0x800) { out[0] = 0xC0 | (code >> 6); out[1] = 0x80 | (code & 0x3F); return 2; }
  if (code < 0x10000) { out[0] = 0xE0 | (code >> 12); out[1] = 0x80 | ((code >> 6) & 0x3F); out[2] = 0x80 | (code & 0x3F); return 3; }
  out[0] = 0xF0 | (code >> 18); out[1] = 0x80 | ((code >> 12) & 0x3F); out[2] = 0x80 | ((code >> 6) & 0x3F); out[3] = 0x80 | (code & 0x3F); return 4;
}
}
