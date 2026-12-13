#include "lab/Pn532Protocol.h"

#include <cstdio>

namespace pn532 {

size_t buildCommand(uint8_t command, const uint8_t* data, size_t dataLength, uint8_t* out,
                    size_t capacity) {
  const size_t len = dataLength + 2;  // TFI + command + data
  const size_t total = len + 7;       // preamble, start code (2), LEN, LCS, ..., DCS, postamble
  if (out == nullptr || len > 0xFF || total > capacity) return 0;
  size_t n = 0;
  out[n++] = 0x00;
  out[n++] = 0x00;
  out[n++] = 0xFF;
  out[n++] = static_cast<uint8_t>(len);
  out[n++] = static_cast<uint8_t>(0x100 - len);
  uint8_t sum = kHostToPn532 + command;
  out[n++] = kHostToPn532;
  out[n++] = command;
  for (size_t i = 0; i < dataLength; ++i) {
    out[n++] = data[i];
    sum = static_cast<uint8_t>(sum + data[i]);
  }
  out[n++] = static_cast<uint8_t>(0x100 - sum);
  out[n++] = 0x00;
  return n;
}

namespace {
// Index of the start code "00 FF" (after any number of leading zeros), or -1.
long findStart(const uint8_t* bytes, size_t length) {
  for (size_t i = 0; i + 1 < length; ++i) {
    if (bytes[i] == 0x00 && bytes[i + 1] == 0xFF) return static_cast<long>(i);
    if (bytes[i] != 0x00) return -1;
  }
  return -1;
}
}  // namespace

bool isAck(const uint8_t* bytes, size_t length) {
  const long s = findStart(bytes, length);
  if (s < 0 || static_cast<size_t>(s) + 4 > length) return false;
  return bytes[s + 2] == 0x00 && bytes[s + 3] == 0xFF;
}

bool parseResponse(const uint8_t* bytes, size_t length, uint8_t command, const uint8_t*& payload,
                   size_t& payloadLength) {
  payload = nullptr;
  payloadLength = 0;
  const long s = findStart(bytes, length);
  if (s < 0) return false;
  size_t i = static_cast<size_t>(s) + 2;
  if (i + 2 > length) return false;
  const uint8_t len = bytes[i];
  const uint8_t lcs = bytes[i + 1];
  if (static_cast<uint8_t>(len + lcs) != 0 || len < 2) return false;  // also rejects ACK/NACK
  i += 2;
  if (i + len + 1 > length) return false;
  uint8_t sum = 0;
  for (size_t k = 0; k < len; ++k) sum = static_cast<uint8_t>(sum + bytes[i + k]);
  if (static_cast<uint8_t>(sum + bytes[i + len]) != 0) return false;
  if (bytes[i] != kPn532ToHost || bytes[i + 1] != static_cast<uint8_t>(command + 1)) return false;
  payload = bytes + i + 2;
  payloadLength = len - 2;
  return true;
}

bool parseFirmware(const uint8_t* payload, size_t length, Firmware& out) {
  if (payload == nullptr || length < 4) return false;
  out.ic = payload[0];
  out.version = payload[1];
  out.revision = payload[2];
  out.support = payload[3];
  return true;
}

int parseTypeA(const uint8_t* payload, size_t length, TypeACard& card) {
  card = TypeACard();
  if (payload == nullptr || length < 1) return -1;
  const uint8_t targets = payload[0];
  if (targets == 0) return 0;
  // Tg, SENS_RES (2), SEL_RES, NFCIDLength, NFCID1...
  if (length < 6) return -1;
  card.atqa = static_cast<uint16_t>((payload[2] << 8) | payload[3]);
  card.sak = payload[4];
  const uint8_t uidLength = payload[5];
  if (uidLength != 4 && uidLength != 7 && uidLength != 10) return -1;
  if (length < 6u + uidLength) return -1;
  card.uidLength = uidLength;
  for (uint8_t i = 0; i < uidLength; ++i) card.uid[i] = payload[6 + i];
  if (length > 6u + uidLength) card.atsLength = payload[6 + uidLength];
  return 1;
}

const char* cardType(const TypeACard& card) {
  switch (card.sak) {
    case 0x09:
      return "MIFARE Mini";
    case 0x08:
    case 0x88:
      return "MIFARE Classic 1K";
    case 0x18:
      return "MIFARE Classic 4K";
    case 0x10:
      return "MIFARE Plus 2K";
    case 0x11:
      return "MIFARE Plus 4K";
    case 0x00:
      return card.atqa == 0x0044 ? "MIFARE Ultralight / NTAG" : "ISO 14443-3A";
    case 0x28:
    case 0x38:
      return "SmartMX (emulação Classic)";
    case 0x20:
      if (card.atqa == 0x0344) return "MIFARE DESFire";
      return "ISO 14443-4 (cartão inteligente)";
    default:
      break;
  }
  if (card.sak & 0x20) return "ISO 14443-4 (cartão inteligente)";
  return "ISO 14443-A";
}

void formatUid(const TypeACard& card, char* out, size_t size) {
  if (out == nullptr || size == 0) return;
  out[0] = '\0';
  size_t n = 0;
  for (uint8_t i = 0; i < card.uidLength && n + 3 < size; ++i) {
    n += static_cast<size_t>(snprintf(out + n, size - n, i == 0 ? "%02X" : ":%02X", card.uid[i]));
  }
}

}  // namespace pn532
