#pragma once

#include <Arduino.h>
#include <SPI.h>

#include "lab/RadioMath.h"

class SpiBus;

// Optional external nRF24L01+ module (CS GPIO44, CE GPIO43 on the shared
// SPI bus).  LilyGO lists it as an add-on, and GPIO43/44 are also the
// external UART, so it is only probed when the user asks for it.
//
// Presence and initialization only: CE stays low the whole time (the radio
// never enters TX or RX) and no payload command exists in this driver.
class Nrf24 {
 public:
  void begin(SPIClass& spi, SpiBus& bus);
  // Reads the identity registers, writes and restores a test value, powers
  // up to standby and back down.  Leaves the module powered down.
  radio::Nrf24Probe probe();
  const char* error() const { return error_; }

 private:
  uint8_t command(uint8_t cmd, uint8_t value, uint8_t* status);
  uint8_t readRegister(uint8_t reg, uint8_t* status = nullptr);
  void writeRegister(uint8_t reg, uint8_t value);

  SPIClass* spi_{nullptr};
  SpiBus* bus_{nullptr};
  const char* error_{""};
};
