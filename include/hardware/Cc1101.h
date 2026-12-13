#pragma once

#include <Arduino.h>
#include <SPI.h>

class SpiBus;

// TI CC1101 Sub-GHz transceiver on the shared SPI bus (CS GPIO12) with the
// board's RF switch (SW1 GPIO47, SW0 GPIO48).
//
// Diagnostics and reception only.  This driver has no transmit path: the
// strobe set below has no STX/SFSTXON, PATABLE and the TX FIFO are never
// written, and tools/check-project.mjs fails the build if that changes.
// Every access takes the SPI lock (the bus is shared with the display and
// the MicroSD).
class Cc1101 {
 public:
  struct Info {
    bool responded{false};
    uint8_t partnum{0xFF};
    uint8_t version{0xFF};
    uint8_t marcState{0xFF};
  };

  void begin(SPIClass& spi, SpiBus& bus);
  // Reset, read the chip identity and state, leave it idle.
  Info probe();
  // Configure for receiving at `band` (radio::cc1101Band) and enter RX.
  bool startReceiving(size_t band);
  // Current RSSI in dBm (valid while receiving).
  bool readRssi(float& dbm, uint8_t& marcState);
  // Idle, then power down (about 200 nA).
  void sleep();
  // Boot: reset the chip (it powers up idle, drawing about 1.7 mA) and put
  // it to sleep.  True when it answered with a plausible identity.
  bool powerDown();
  bool receiving() const { return receiving_; }
  const char* error() const { return error_; }

 private:
  enum Strobe : uint8_t {
    kSres = 0x30,
    kScal = 0x33,
    kSrx = 0x34,
    kSidle = 0x36,
    kSpwd = 0x39,
    kSfrx = 0x3A,
    kSnop = 0x3D,
  };
  bool select();  // CS low and wait for the chip (MISO low)
  void deselect();
  uint8_t strobe(Strobe command);
  uint8_t readStatus(uint8_t address);
  void writeRegister(uint8_t address, uint8_t value);
  bool resetLocked();
  void setBand(size_t band);

  SPIClass* spi_{nullptr};
  SpiBus* bus_{nullptr};
  bool receiving_{false};
  const char* error_{""};
};
