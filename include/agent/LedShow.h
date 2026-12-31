#pragma once

#include <cstddef>
#include <cstdint>

// Light effects of the LED ring that the AI and the reminders can start.
// Pure logic: the colours of the eight LEDs at a moment in time.
namespace agent {

struct LedShow {
  enum class Effect : uint8_t { kSolid, kBlink, kBreathe, kSpin, kRainbow };
  static constexpr uint8_t kCount = 8;

  Effect effect{Effect::kSolid};
  uint32_t color{0xD95A20};  // 0xRRGGBB

  void frame(uint32_t elapsedMs, uint8_t out[kCount][3]) const;
  // Portuguese names used by the tool: "fixo", "piscar", "respirar", "girar", "arco-iris".
  static bool parseEffect(const char* name, Effect& out);
  // "#RRGGBB", "RRGGBB" or a colour name in Portuguese.
  static bool parseColor(const char* text, uint32_t& out);
};

}  // namespace agent
