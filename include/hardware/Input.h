#pragma once

#include <Arduino.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "core/Event.h"
#include "hardware/EncoderLogic.h"

// Encoder and buttons.
//
// The encoder is decoded in a GPIO interrupt (hardware/EncoderLogic.h), so
// no edge is lost.  A task of its own ("entrada", every 2 ms, above the main
// loop) turns the counts into events and reads the two buttons: click on
// release, long press as soon as the threshold is reached.  Steps need a
// full detent counted from where the knob rests and a single step is
// reported once the knob settles, which keeps a worn encoder from
// multiplying turns; the knob's own button ignores a press that is a nudge
// while turning, and turning stops counting while the knob is pushed.
// Events go to the queue given to begin(); the main loop reads them.
class Input {
 public:
  void begin(QueueHandle_t eventQueue);
  // transitionsPerStep: quadrature transitions per detent (1, 2 or 4).
  // Safe to call from the main loop while the input task runs.
  void configure(bool invert, uint8_t transitionsPerStep);
  // The same event from somewhere else (the phone); from any task.
  void press(InputEventType type) { emit(type); }

 private:
  struct Button {
    gpio_num_t pin;
    bool pressed;
    bool longFired;
    bool ignored;  // a nudge while turning: no click, no long press
    uint32_t pressedAt;
    uint32_t changedAt;
    InputEventType click;
    InputEventType longPress;
  };

  static void taskMain(void* self);
  void poll();
  void emit(InputEventType type);
  void pollButton(Button& button, uint32_t now, encoder::PushGuard* guard);

  QueueHandle_t eventQueue_{nullptr};
  TaskHandle_t task_{nullptr};
  Button primary_{};
  Button back_{};
  // invert_, transitionsPerStep_ and stepper_ are shared with configure():
  // only touched inside the encoder's critical section.
  bool invert_{false};
  uint8_t transitionsPerStep_{2};
  encoder::Stepper stepper_;
  encoder::PushGuard guard_;  // input task only
};
