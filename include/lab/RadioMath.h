#pragma once

#include <cstddef>
#include <cstdint>

// Register arithmetic and decoding for the CC1101 (Sub-GHz) and the optional
// nRF24L01+ (2.4 GHz).  Pure logic, tested on the host.  The drivers in
// src/hardware only receive or read registers: neither has a transmit path.
namespace radio {

// ---------------------------------------------------------------- CC1101

constexpr uint32_t kCc1101CrystalHz = 26000000;

// Frequency word for FREQ2..FREQ0 (f_carrier = f_xosc / 2^16 * FREQ).
uint32_t cc1101FrequencyWord(uint32_t hz);
uint32_t cc1101FrequencyHz(uint32_t word);

// RSSI status register to dBm (datasheet section 17.3, offset 74 dB).
float cc1101RssiDbm(uint8_t raw);

// MARCSTATE value (low 5 bits) to a short Portuguese label.
const char* cc1101StateName(uint8_t marcState);

// The board's RF switch (SW1, SW0) per band: 315 MHz = 1/0, 433 MHz = 1/1,
// 868/915 MHz = 0/1 (LilyGO T-Embed CC1101 schematic).
struct Band {
  const char* label;
  uint32_t hz;
  bool sw1;
  bool sw0;
};
constexpr size_t kBandCount = 4;
const Band& cc1101Band(size_t index);

// Whether PARTNUM/VERSION look like a CC1101 answering (not a floating bus).
bool cc1101Plausible(uint8_t partnum, uint8_t version);

// ---------------------------------------------------------------- nRF24L01+

struct Nrf24Probe {
  uint8_t status{0};
  uint8_t config{0};
  uint8_t setupAw{0};
  uint8_t rfChannel{0};
  uint8_t rfSetup{0};
  uint8_t fifoStatus{0};
  bool roundTrip{false};  // a written test value read back (then restored)
  bool powerUp{false};    // PWR_UP set and read back (then cleared)
};

enum class Nrf24Verdict : uint8_t { kAbsentHigh, kAbsentLow, kInconsistent, kPresent };
Nrf24Verdict nrf24Classify(const Nrf24Probe& probe);
const char* nrf24VerdictText(Nrf24Verdict verdict);

}  // namespace radio
