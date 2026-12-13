#pragma once

#include <Arduino.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "core/Event.h"
#include "hardware/EncoderLogic.h"

// Encoder and buttons.
//
// The encoder is decoded in a GPIO interrupt (hardware/EncoderLogic.h), so
// no edge is lost while the UI pushes a frame; steps only exist at detents
// and a single step is reported once the knob settles, which keeps a worn
// encoder from multiplying turns.  poll() (main loop) turns the detents into
// events and handles the two buttons: click on release, long press as soon
// as the threshold is reached, and an encoder press right after a turn step
// ignored.
class Input {
 public:
  void begin(QueueHandle_t eventQueue);
  void poll();
  // transitionsPerStep: quadrature transitions per detent (1, 2 or 4).
  void configure(bool invert, uint8_t transitionsPerStep);

 private:
  struct Button {
    gpio_num_t pin;
    bool pressed;
    bool longFired;
    bool ignored;  // pressed during the turn guard: no click, no long press
    uint32_t pressedAt;
    uint32_t changedAt;
    InputEventType click;
    InputEventType longPress;
  };

  void emit(InputEventType type);
  void pollButton(Button& button, uint32_t now, uint32_t guardUntil);

  QueueHandle_t eventQueue_{nullptr};
  Button primary_{};
  Button back_{};
  bool invert_{false};
  uint8_t transitionsPerStep_{2};
  encoder::Stepper stepper_;
  uint32_t lastTurnMs_{0};
};
