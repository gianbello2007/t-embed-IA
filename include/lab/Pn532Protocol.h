#pragma once

#include <cstddef>
#include <cstdint>

// PN532 host protocol (NXP UM0701-02): frame building and parsing, and what a
// type A card's answer to InListPassiveTarget says about it.  Pure logic,
// tested on the host; src/hardware/Pn532.cpp moves the bytes over I2C.
//
// Only identification commands are used: firmware version, SAM
// configuration, RF configuration and InListPassiveTarget.  Nothing reads
// card memory or writes to a card.
namespace pn532 {

constexpr uint8_t kHostToPn532 = 0xD4;
constexpr uint8_t kPn532ToHost = 0xD5;

constexpr uint8_t kCmdGetFirmwareVersion = 0x02;
constexpr uint8_t kCmdSamConfiguration = 0x14;
constexpr uint8_t kCmdRfConfiguration = 0x32;
constexpr uint8_t kCmdInListPassiveTarget = 0x4A;

// Largest frame this firmware builds or accepts.
constexpr size_t kMaxFrame = 64;

// Builds "00 00 FF LEN LCS D4 cmd data DCS 00".  Returns the frame length,
// 0 if it does not fit.
size_t buildCommand(uint8_t command, const uint8_t* data, size_t dataLength, uint8_t* out,
                    size_t capacity);

// "00 00 FF 00 FF 00", optionally after leading zeros.
bool isAck(const uint8_t* bytes, size_t length);

// Finds and checks a normal information frame answering `command`
// (TFI D5, code command + 1, valid LCS and DCS).  On success `payload`
// points into `bytes` at the first byte after the response code.
bool parseResponse(const uint8_t* bytes, size_t length, uint8_t command, const uint8_t*& payload,
                   size_t& payloadLength);

struct Firmware {
  uint8_t ic{0};        // 0x32 for the PN532
  uint8_t version{0};
  uint8_t revision{0};
  uint8_t support{0};   // bit 0 ISO/IEC 14443 type A, bit 1 type B, bit 2 ISO 18092
};
bool parseFirmware(const uint8_t* payload, size_t length, Firmware& out);

struct TypeACard {
  uint16_t atqa{0};      // SENS_RES
  uint8_t sak{0};        // SEL_RES
  uint8_t uidLength{0};  // 4, 7 or 10
  uint8_t uid[10]{};
  uint8_t atsLength{0};  // ISO/IEC 14443-4 cards answer with an ATS
};
// Payload of InListPassiveTarget (106 kbps type A).  Returns the number of
// targets found (0 or 1); `card` is filled when it is 1.
int parseTypeA(const uint8_t* payload, size_t length, TypeACard& card);

// Best guess of the card family from ATQA and SAK (NXP AN10833).
const char* cardType(const TypeACard& card);

// "04:A2:1B:7C" into `out`.
void formatUid(const TypeACard& card, char* out, size_t size);

}  // namespace pn532
