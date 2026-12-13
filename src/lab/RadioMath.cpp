#include "lab/RadioMath.h"

namespace radio {

uint32_t cc1101FrequencyWord(uint32_t hz) {
  // Rounded: (hz * 2^16 + xosc/2) / xosc, in 64 bits.
  const uint64_t word = ((static_cast<uint64_t>(hz) << 16) + kCc1101CrystalHz / 2) / kCc1101CrystalHz;
  return static_cast<uint32_t>(word & 0xFFFFFF);
}

uint32_t cc1101FrequencyHz(uint32_t word) {
  return static_cast<uint32_t>((static_cast<uint64_t>(word & 0xFFFFFF) * kCc1101CrystalHz + 32768) >> 16);
}

float cc1101RssiDbm(uint8_t raw) {
  const int value = raw >= 128 ? static_cast<int>(raw) - 256 : raw;
  return value / 2.0f - 74.0f;
}

const char* cc1101StateName(uint8_t marcState) {
  switch (marcState & 0x1F) {
    case 0x00:
      return "dormindo";
    case 0x01:
      return "ocioso";
    case 0x02:
      return "XOFF";
    case 0x03:
    case 0x04:
    case 0x05:
      return "ligando o sintetizador";
    case 0x06:
    case 0x07:
      return "aguardando";
    case 0x08:
      return "calibrando";
    case 0x09:
    case 0x0A:
    case 0x0B:
    case 0x0C:
      return "preparando recepção";
    case 0x0D:
    case 0x0E:
    case 0x0F:
      return "recebendo";
    case 0x10:
      return "TX→RX";
    case 0x11:
      return "estouro do FIFO de recepção";
    case 0x12:
      return "pronto para TX";
    case 0x13:
    case 0x14:
    case 0x15:
      return "transmitindo";
    case 0x16:
      return "estouro do FIFO de transmissão";
    default:
      break;
  }
  return "?";
}

namespace {
const Band kBands[kBandCount] = {
    {"315 MHz", 315000000, true, false},
    {"433,92 MHz", 433920000, true, true},
    {"868,35 MHz", 868350000, false, true},
    {"915 MHz", 915000000, false, true},
};
}  // namespace

const Band& cc1101Band(size_t index) {
  return kBands[index < kBandCount ? index : 1];
}

bool cc1101Plausible(uint8_t partnum, uint8_t version) {
  // PARTNUM is 0x00; VERSION is 0x14 on current parts (0x04 and 0x17 are
  // seen on older lots and clones).  0x00/0x00 or 0xFF/0xFF is an empty bus.
  return partnum == 0x00 && version != 0x00 && version != 0xFF;
}

Nrf24Verdict nrf24Classify(const Nrf24Probe& p) {
  const uint8_t values[] = {p.status, p.config, p.setupAw, p.rfChannel, p.rfSetup, p.fifoStatus};
  bool allHigh = true, allLow = true;
  for (uint8_t v : values) {
    allHigh = allHigh && v == 0xFF;
    allLow = allLow && v == 0x00;
  }
  if (allHigh && !p.roundTrip) return Nrf24Verdict::kAbsentHigh;
  if (allLow && !p.roundTrip) return Nrf24Verdict::kAbsentLow;
  // Real part: SETUP_AW 1..3, STATUS bit 7 and CONFIG bit 7 read as 0,
  // RF_CH below 126, and the written value came back.
  const bool sane = p.setupAw >= 1 && p.setupAw <= 3 && (p.status & 0x80) == 0 &&
                    (p.config & 0x80) == 0 && p.rfChannel < 126;
  if (sane && p.roundTrip && p.powerUp) return Nrf24Verdict::kPresent;
  return Nrf24Verdict::kInconsistent;
}

const char* nrf24VerdictText(Nrf24Verdict verdict) {
  switch (verdict) {
    case Nrf24Verdict::kAbsentHigh:
      return "Nenhum módulo: todas as leituras 0xFF";
    case Nrf24Verdict::kAbsentLow:
      return "Nenhum módulo: todas as leituras 0x00";
    case Nrf24Verdict::kInconsistent:
      return "Resposta inconsistente (fiação ou outro dispositivo)";
    case Nrf24Verdict::kPresent:
      return "nRF24L01+ respondeu e foi inicializado";
  }
  return "?";
}

}  // namespace radio
