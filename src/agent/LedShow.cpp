#include "agent/LedShow.h"

#include <math.h>
#include <string.h>

namespace agent {
namespace {
void hue(uint8_t angle, uint8_t out[3]) {
  const uint8_t part = angle / 85;
  const uint8_t up = static_cast<uint8_t>((angle % 85) * 3);
  const uint8_t down = static_cast<uint8_t>(255 - up);
  out[0] = part == 0 ? down : part == 2 ? up : 0;
  out[1] = part == 0 ? up : part == 1 ? down : 0;
  out[2] = part == 1 ? up : part == 2 ? down : 0;
  if (angle == 255) {
    out[0] = 255;
    out[1] = out[2] = 0;
  }
}
}  // namespace

void LedShow::frame(uint32_t ms, uint8_t out[kCount][3]) const {
  const uint8_t base[3] = {static_cast<uint8_t>(color >> 16), static_cast<uint8_t>(color >> 8),
                           static_cast<uint8_t>(color)};
  for (uint8_t i = 0; i < kCount; ++i) {
    float level = 1.0f;
    switch (effect) {
      case Effect::kSolid:
        break;
      case Effect::kBlink:
        level = ms % 700 < 350 ? 1.0f : 0.0f;
        break;
      case Effect::kBreathe:
        level = 0.06f + 0.94f * (0.5f - 0.5f * cosf(static_cast<float>(ms % 3000) / 3000.0f * 6.2831853f));
        break;
      case Effect::kSpin: {
        const uint8_t head = static_cast<uint8_t>((ms / 80) % kCount);
        const uint8_t behind = static_cast<uint8_t>((head + kCount - i) % kCount);
        level = behind == 0 ? 1.0f : behind == 1 ? 0.45f : behind == 2 ? 0.15f : 0.0f;
        break;
      }
      case Effect::kRainbow: {
        hue(static_cast<uint8_t>(ms / 12 + i * 32), out[i]);
        continue;
      }
    }
    for (uint8_t c = 0; c < 3; ++c) out[i][c] = static_cast<uint8_t>(base[c] * level + 0.5f);
  }
}

bool LedShow::parseEffect(const char* name, Effect& out) {
  struct Name {
    const char* text;
    Effect effect;
  };
  static const Name kNames[] = {{"fixo", Effect::kSolid},
                                {"piscar", Effect::kBlink},
                                {"respirar", Effect::kBreathe},
                                {"girar", Effect::kSpin},
                                {"arco-iris", Effect::kRainbow}};
  for (const Name& candidate : kNames) {
    if (strcmp(candidate.text, name) == 0) {
      out = candidate.effect;
      return true;
    }
  }
  return false;
}

bool LedShow::parseColor(const char* text, uint32_t& out) {
  struct Name {
    const char* text;
    uint32_t color;
  };
  static const Name kNames[] = {{"vermelho", 0xFF0000}, {"verde", 0x00FF00},   {"azul", 0x0000FF},
                                {"amarelo", 0xFFB000},  {"laranja", 0xFF5000}, {"roxo", 0x8000FF},
                                {"rosa", 0xFF2080},     {"ciano", 0x00FFFF},   {"branco", 0xFFFFFF}};
  for (const Name& name : kNames) {
    if (strcmp(name.text, text) == 0) {
      out = name.color;
      return true;
    }
  }
  if (*text == '#') ++text;
  if (strlen(text) != 6) return false;
  uint32_t value = 0;
  for (uint8_t i = 0; i < 6; ++i) {
    const char c = text[i];
    const int digit = c >= '0' && c <= '9'   ? c - '0'
                      : c >= 'a' && c <= 'f' ? c - 'a' + 10
                      : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                             : -1;
    if (digit < 0) return false;
    value = value << 4 | static_cast<uint32_t>(digit);
  }
  out = value;
  return true;
}

}  // namespace agent
