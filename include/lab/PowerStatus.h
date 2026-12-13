#pragma once

#include <cstddef>
#include <cstdint>

// Decoding of the BQ25896 charger status/fault registers and the BQ27220
// BatteryStatus flags.  Pure logic, tested on the host.  The firmware only
// reads these chips (see Battery.h): nothing here writes a register.
namespace power {

struct ChargerStatus {
  const char* input{""};    // VBUS_STAT
  const char* charge{""};   // CHRG_STAT
  bool powerGood{false};    // PG_STAT
  bool vsysRegulation{false};  // VSYS_STAT: battery below VSYSMIN
};
ChargerStatus decodeReg0B(uint8_t reg0b);

// REG0C faults as a short text ("nenhuma" when clear).
void describeFaults(uint8_t reg0c, char* out, size_t size);

// REG14: part number (bits 5:3, 000 = BQ25896) and revision (bits 1:0).
bool isBq25896(uint8_t reg14);
uint8_t chargerRevision(uint8_t reg14);

// BQ27220 BatteryStatus() flags as text: "descarregando, bateria presente".
void describeGaugeFlags(uint16_t flags, char* out, size_t size);

// "3 h 25 min", "45 min" or "—" (0xFFFF means not available).
void formatMinutes(uint16_t minutes, char* out, size_t size);

}  // namespace power
