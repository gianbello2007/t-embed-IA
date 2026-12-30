#include "hardware/Rgb.h"

#include <FastLED.h>

#include "BoardPins.h"

namespace {
CRGB leds[pins::kRgbCount];

CRGB colorFor(LedStatus status) {
  switch (status) {
    case LedStatus::kBooting:
      return CRGB(70, 24, 6);   // terracotta
    case LedStatus::kReady:
      return CRGB(46, 14, 3);
    case LedStatus::kWarning:
      return CRGB(50, 24, 0);
    case LedStatus::kError:
      return CRGB(50, 0, 8);
  }
  return CRGB::Black;
}
}  // namespace

void Rgb::begin() {
  FastLED.addLeds<WS2812B, pins::kRgbData, GRB>(leds, pins::kRgbCount);
  FastLED.setBrightness(20);
  setStatus(LedStatus::kBooting);
}

void Rgb::setStatus(LedStatus status) {
  status_ = status;
  if (script_ || suspended_) return;
  fill_solid(leds, pins::kRgbCount, colorFor(status_));
  FastLED.show();
}

void Rgb::setBrightness(uint8_t brightness) {
  FastLED.setBrightness(brightness);
  FastLED.show();
}

void Rgb::setActivity(bool active, uint32_t color) {
  activity_ = active;
  activityColor_ = color;
  if (!active && !script_) setStatus(status_);
}

int Rgb::count() const { return pins::kRgbCount; }

void Rgb::beginScript() {
  portENTER_CRITICAL(&mux_);
  memset(scriptColors_, 0, sizeof(scriptColors_));
  script_ = true;
  scriptDirty_ = true;
  restore_ = false;
  portEXIT_CRITICAL(&mux_);
}

void Rgb::setScriptPixel(int index, uint8_t red, uint8_t green, uint8_t blue) {
  portENTER_CRITICAL(&mux_);
  for (int i = 0; i < pins::kRgbCount; ++i) {
    if (index < 0 || index == i) {
      scriptColors_[i][0] = red;
      scriptColors_[i][1] = green;
      scriptColors_[i][2] = blue;
    }
  }
  scriptDirty_ = true;
  portEXIT_CRITICAL(&mux_);
}

void Rgb::endScript() { restore_ = true; }

void Rgb::setSuspended(bool suspended) {
  if (suspended == suspended_) return;
  suspended_ = suspended;
  if (suspended_) {
    FastLED.clear(true);
  } else if (!script_) {
    setStatus(status_);
  }
}

void Rgb::tick() {
  if (suspended_ && !script_) return;
  if (restore_) {
    restore_ = false;
    script_ = false;
    setStatus(status_);
    return;
  }
  if (script_) {
    // The global brightness setting still caps what a script shows.
    if (!scriptDirty_ || millis() - lastFrame_ < 16) return;
    lastFrame_ = millis();
    portENTER_CRITICAL(&mux_);
    for (uint8_t i = 0; i < pins::kRgbCount; ++i) {
      leds[i] = CRGB(scriptColors_[i][0], scriptColors_[i][1], scriptColors_[i][2]);
    }
    scriptDirty_ = false;
    portEXIT_CRITICAL(&mux_);
    FastLED.show();
    return;
  }
  if (!activity_ || millis() - lastFrame_ < 40) return;
  lastFrame_ = millis();
  // A soft comet running around the 8 LEDs.
  const uint8_t head = (millis() / 90) % pins::kRgbCount;
  const CRGB base(activityColor_);
  for (uint8_t i = 0; i < pins::kRgbCount; ++i) {
    const uint8_t distance = (head + pins::kRgbCount - i) % pins::kRgbCount;
    CRGB c = base;
    c.nscale8(distance == 0 ? 255 : distance == 1 ? 90 : distance == 2 ? 30 : 0);
    leds[i] = c;
  }
  FastLED.show();
}
