#pragma once

#include <Arduino.h>
#include <SPI.h>

class Storage {
 public:
  // `spi` must be the display's SPIClass (Display::spi()): one host for the
  // whole shared bus.
  bool begin(SPIClass& spi);
  bool isMounted() const;
  uint64_t totalBytes() const;
  uint64_t usedBytes() const;
  const char* lastError() const;

 private:
  bool mounted_{false};
  const char* lastError_{"not initialized"};
};
