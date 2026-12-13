#pragma once

#include <stdint.h>

// Pure screen and clock policy behind PowerManager (tested on the computer by
// tests/host/test_health.cpp).
namespace power {

enum class Screen : uint8_t { kOn, kDimmed, kOff };

// What the screen should be after `idleMs` without input.  A stage set to 0
// is disabled.  When "off" comes before "dim", the screen goes straight off.
Screen screenFor(uint32_t idleMs, uint16_t dimAfterS, uint16_t offAfterS);
const char* screenLabel(Screen screen);

constexpr uint32_t kNormalCpuMhz = 240;
constexpr uint32_t kSavingCpuMhz = 80;  // lowest clock that keeps Wi-Fi and the 80 MHz APB
uint32_t cpuMhzFor(Screen screen, bool powerSave);

// Options offered in Configurações → Tela (seconds; 0 = never).
constexpr uint16_t kDimOptions[] = {15, 30, 60, 120, 300, 0};
constexpr uint8_t kDimOptionCount = sizeof(kDimOptions) / sizeof(kDimOptions[0]);
constexpr uint16_t kOffOptions[] = {60, 120, 300, 600, 1800, 0};
constexpr uint8_t kOffOptionCount = sizeof(kOffOptions) / sizeof(kOffOptions[0]);
// The next option after `current` (unknown values restart the list).
uint16_t nextOption(const uint16_t* options, uint8_t count, uint16_t current);

}  // namespace power
