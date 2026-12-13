#include "core/PowerPolicy.h"

namespace power {

Screen screenFor(uint32_t idleMs, uint16_t dimAfterS, uint16_t offAfterS) {
  if (offAfterS > 0 && idleMs >= offAfterS * 1000UL) return Screen::kOff;
  if (dimAfterS > 0 && idleMs >= dimAfterS * 1000UL) return Screen::kDimmed;
  return Screen::kOn;
}

const char* screenLabel(Screen screen) {
  switch (screen) {
    case Screen::kOn:
      return "ligada";
    case Screen::kDimmed:
      return "escurecida";
    case Screen::kOff:
      return "desligada";
  }
  return "";
}

uint32_t cpuMhzFor(Screen screen, bool powerSave) {
  return screen == Screen::kOff && powerSave ? kSavingCpuMhz : kNormalCpuMhz;
}

uint16_t nextOption(const uint16_t* options, uint8_t count, uint16_t current) {
  uint8_t index = 0;
  while (index < count && options[index] != current) ++index;
  if (index == count) return options[0];
  return options[(index + 1) % count];
}

}  // namespace power
