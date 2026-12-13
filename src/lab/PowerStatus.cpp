#include "lab/PowerStatus.h"

#include <cstdio>
#include <cstring>

namespace power {
namespace {

void append(char* out, size_t size, size_t& n, const char* text) {
  if (n >= size) return;
  const int written = snprintf(out + n, size - n, "%s%s", n == 0 ? "" : ", ", text);
  if (written > 0) n += static_cast<size_t>(written);
  if (n >= size) n = size - 1;
}

}  // namespace

ChargerStatus decodeReg0B(uint8_t reg) {
  static const char* const kInput[8] = {"sem entrada",          "USB (SDP, 500 mA)",
                                        "USB CDP (1,5 A)",      "carregador DCP (3,25 A)",
                                        "carregador HVDCP",     "adaptador desconhecido",
                                        "adaptador não padrão", "OTG (placa fornecendo)"};
  static const char* const kCharge[4] = {"sem carga", "pré-carga", "carga rápida", "carga completa"};
  ChargerStatus s;
  s.input = kInput[(reg >> 5) & 0x07];
  s.charge = kCharge[(reg >> 3) & 0x03];
  s.powerGood = (reg & 0x04) != 0;
  s.vsysRegulation = (reg & 0x01) != 0;
  return s;
}

void describeFaults(uint8_t reg, char* out, size_t size) {
  if (out == nullptr || size == 0) return;
  out[0] = '\0';
  size_t n = 0;
  if (reg & 0x80) append(out, size, n, "watchdog");
  if (reg & 0x40) append(out, size, n, "boost");
  switch ((reg >> 4) & 0x03) {
    case 1:
      append(out, size, n, "entrada");
      break;
    case 2:
      append(out, size, n, "temperatura do chip");
      break;
    case 3:
      append(out, size, n, "tempo de carga esgotado");
      break;
    default:
      break;
  }
  if (reg & 0x08) append(out, size, n, "sobretensão da bateria");
  switch (reg & 0x07) {
    case 2:
      append(out, size, n, "NTC morno");
      break;
    case 3:
      append(out, size, n, "NTC frio");
      break;
    case 5:
      append(out, size, n, "NTC gelado");
      break;
    case 6:
      append(out, size, n, "NTC quente");
      break;
    default:
      break;
  }
  if (n == 0) snprintf(out, size, "nenhuma");
}

bool isBq25896(uint8_t reg14) {
  return ((reg14 >> 3) & 0x07) == 0x00;
}

uint8_t chargerRevision(uint8_t reg14) {
  return reg14 & 0x03;
}

void describeGaugeFlags(uint16_t flags, char* out, size_t size) {
  if (out == nullptr || size == 0) return;
  out[0] = '\0';
  size_t n = 0;
  append(out, size, n, (flags & 0x0001) ? "descarregando" : "carregando ou em repouso");
  if (flags & 0x0200) append(out, size, n, "carga completa");
  if (flags & 0x8000) append(out, size, n, "descarga completa");
  if (!(flags & 0x0008)) append(out, size, n, "bateria NÃO detectada");
  if (flags & 0x0002) append(out, size, n, "desligamento do sistema");
  if (flags & 0x0400) append(out, size, n, "temperatura alta na descarga");
  if (flags & 0x0800) append(out, size, n, "temperatura alta na carga");
  if (flags & 0x0100) append(out, size, n, "carga inibida");
  if (flags & 0x1000) append(out, size, n, "medidor em repouso");
}

void formatMinutes(uint16_t minutes, char* out, size_t size) {
  if (out == nullptr || size == 0) return;
  if (minutes == 0xFFFF) {
    snprintf(out, size, "—");
  } else if (minutes >= 60) {
    snprintf(out, size, "%u h %02u min", minutes / 60u, minutes % 60u);
  } else {
    snprintf(out, size, "%u min", static_cast<unsigned>(minutes));
  }
}

}  // namespace power
