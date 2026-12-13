#pragma once

#include <Arduino.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "core/Event.h"

// Encoder and buttons.
//
// The encoder is decoded in a GPIO interrupt with a quadrature state table,
// so no edge is lost while the UI pushes a frame.  poll() (main loop) turns
// the accumulated transitions into one event per detent and handles the two
// buttons: click on release, long press as soon as the threshold is reached.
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
    uint32_t pressedAt;
    uint32_t changedAt;
    InputEventType click;
    InputEventType longPress;
  };

  void emit(InputEventType type);
  void pollButton(Button& button, uint32_t now);

  QueueHandle_t eventQueue_{nullptr};
  Button primary_{};
  Button back_{};
  bool invert_{false};
  uint8_t transitionsPerStep_{2};
  int32_t pending_{0};
};
