#include "hardware/Rgb.h"

#include <FastLED.h>

#include "BoardPins.h"

namespace {
CRGB leds[pins::kRgbCount];

CRGB colorFor(LedStatus status) {
  switch (status) {
    case LedStatus::kBooting:
      return CRGB(10, 20, 55);
    case LedStatus::kReady:
      return CRGB(0, 40, 20);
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
  if (!active) setStatus(status_);
}

void Rgb::tick() {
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
