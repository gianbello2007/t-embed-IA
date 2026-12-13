#pragma once

#include <Arduino.h>

#include "lab/Pn532Protocol.h"

// PN532 NFC controller on the shared I2C bus (0x24, reset GPIO45, IRQ
// GPIO17).  Non-blocking: every call sends a command or reads a short
// status, and the answer is picked up by poll() on later frames, so the
// interface keeps drawing while the reader waits for a card.
//
// Identification only (UID, ATQA, SAK, family): no card memory is read and
// nothing is written to a card.  The RF field is switched off when the Lab
// screen closes.
class Pn532 {
 public:
  enum class State : uint8_t { kOff, kStarting, kReady, kScanning, kError };

  void start();  // wake, firmware version, SAM configuration, retry limit
  void stop();   // RF field off
  void hardReset();  // pulse the reset line, then start() again
  void poll();   // call every frame

  State state() const { return state_; }
  const pn532::Firmware& firmware() const { return firmware_; }
  const char* error() const { return error_; }
  // A card answered since the last call (consumes the flag).
  bool takeCard(pn532::TypeACard& card);
  uint32_t scans() const { return scans_; }

 private:
  enum class Step : uint8_t { kNone, kFirmware, kSam, kRetries, kList, kFieldOff };
  bool send(uint8_t command, const uint8_t* data, size_t length, Step next);
  bool ready();
  void fail(const char* message);
  void onResponse(const uint8_t* payload, size_t length);

  State state_{State::kOff};
  Step step_{Step::kNone};
  bool waitingAck_{false};
  uint32_t sentAt_{0};
  uint32_t nextScanAt_{0};
  uint8_t command_{0};
  pn532::Firmware firmware_;
  pn532::TypeACard card_;
  bool cardReady_{false};
  uint32_t scans_{0};
  const char* error_{""};
};
