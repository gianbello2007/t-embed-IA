#pragma once

#include <Arduino.h>

enum class LedStatus : uint8_t { kBooting, kReady, kWarning, kError };

class Rgb {
 public:
  void begin();
  void setStatus(LedStatus status);
  void setBrightness(uint8_t brightness);
  // Animated activity ring (thinking, recording...).  Call tick() often.
  void setActivity(bool active, uint32_t color);
  void tick();

 private:
  LedStatus status_{LedStatus::kBooting};
  bool activity_{false};
  uint32_t activityColor_{0};
  uint32_t lastFrame_{0};
};
