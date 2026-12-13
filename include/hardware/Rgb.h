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
  // Screen off: the ring goes dark until resumed (PowerManager).
  void setSuspended(bool suspended);
  bool suspended() const { return suspended_; }

  // Scripts with the LED permission drive the ring while they run.  These
  // three only touch flags and a buffer (any task may call them); tick(), on
  // the UI task, shows the colours and restores the status afterwards.
  void beginScript();
  void setScriptPixel(int index, uint8_t red, uint8_t green, uint8_t blue);  // -1: all
  void endScript();
  int count() const;

 private:
  LedStatus status_{LedStatus::kBooting};
  bool activity_{false};
  bool suspended_{false};
  uint32_t activityColor_{0};
  uint32_t lastFrame_{0};
  volatile bool script_{false};
  volatile bool scriptDirty_{false};
  volatile bool restore_{false};
  uint8_t scriptColors_[8][3]{};
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
};
