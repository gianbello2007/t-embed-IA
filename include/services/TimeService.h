#pragma once

#include <Arduino.h>
#include <time.h>

class WiFiService;

// Wall clock from NTP (the board has no RTC).  Synchronises once Wi-Fi is up
// and keeps running from the ESP32 timer afterwards.
class TimeService {
 public:
  void begin(const char* posixTimezone);
  void setTimezone(const char* posixTimezone);
  void tick(const WiFiService& wifi);
  bool valid() const;
  // "21:47"
  void formatTime(char* out, size_t size) const;
  // "sáb, 13 de dez"
  void formatDate(char* out, size_t size) const;
  // "2026-12-13 21:47"
  void formatStamp(char* out, size_t size) const;

 private:
  bool requested_{false};
  char timezone_[48]{};
};
