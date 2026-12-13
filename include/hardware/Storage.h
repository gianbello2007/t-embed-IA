#pragma once

#include <Arduino.h>
#include <SPI.h>

class Storage {
 public:
  // `spi` must be the display's SPIClass (Display::spi()): one host for the
  // whole shared bus.
  bool begin(SPIClass& spi);
  // Tries to mount again (card inserted after boot).  Caller holds the SPI lock.
  bool remount();
  bool isMounted() const;
  uint64_t totalBytes() const;
  uint64_t usedBytes() const;
  const char* lastError() const;
  // "/", "/T-EMBED-AI" and its standard folders.
  static bool isSystemPath(const char* path);
  // The standard folders, in creation order (for the Hardware Lab check).
  static size_t systemFolderCount();
  static const char* systemFolder(size_t index);
  // Card details (caller holds the SPI lock): "SDHC", "SDSC", "MMC"...
  const char* cardTypeLabel() const;
  uint64_t cardBytes() const;

 private:
  SPIClass* spi_{nullptr};
  bool mounted_{false};
  const char* lastError_{"not initialized"};
};
