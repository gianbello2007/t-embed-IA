#include "hardware/Input.h"

#include "BoardPins.h"
#include "hardware/EncoderLogic.h"

namespace {
constexpr uint32_t kLongPressMs = 600;
constexpr uint32_t kDebounceMs = 25;
// The input task wakes this often: buttons are read with this precision and
// steps leave the settle filter within it, whatever the interface is drawing.
constexpr uint32_t kPollMs = 2;

// Updated by the interrupt (and by configure()); read by poll(); always
// inside the critical section.
encoder::Decoder decoder;
portMUX_TYPE encoderMux = portMUX_INITIALIZER_UNLOCKED;

inline uint8_t readEncoder() {
  return static_cast<uint8_t>((gpio_get_level(pins::kEncoderA) << 1) | gpio_get_level(pins::kEncoderB));
}

void IRAM_ATTR onEncoderEdge() {
  portENTER_CRITICAL_ISR(&encoderMux);
  decoder.update(readEncoder(), millis());
  portEXIT_CRITICAL_ISR(&encoderMux);
}
}  // namespace

void Input::begin(QueueHandle_t eventQueue) {
  eventQueue_ = eventQueue;
  pinMode(pins::kEncoderA, INPUT_PULLUP);
  pinMode(pins::kEncoderB, INPUT_PULLUP);
  pinMode(pins::kEncoderButton, INPUT_PULLUP);
  pinMode(pins::kUserButton, INPUT_PULLUP);
  portENTER_CRITICAL(&encoderMux);
  decoder.begin(readEncoder(), transitionsPerStep_, millis());
  stepper_.reset(decoder.detent());
  portEXIT_CRITICAL(&encoderMux);
  attachInterrupt(digitalPinToInterrupt(pins::kEncoderA), onEncoderEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(pins::kEncoderB), onEncoderEdge, CHANGE);

  primary_ = {pins::kEncoderButton, false, false, false, 0, 0, InputEventType::kPrimaryClick,
              InputEventType::kPrimaryLongPress};
  back_ = {pins::kUserButton, false, false, false, 0, 0, InputEventType::kBackClick,
           InputEventType::kBackLongPress};

  // Its own task, above the main loop: a frame being drawn no longer delays
  // the buttons, and the press and the steps are compared on the same clock.
  if (task_ == nullptr) {
    xTaskCreatePinnedToCore(taskMain, "entrada", 3072, this, 2, &task_, 1);
  }
}

void Input::taskMain(void* self) {
  Input* input = static_cast<Input*>(self);
  for (;;) {
    input->poll();
    vTaskDelay(pdMS_TO_TICKS(kPollMs) > 0 ? pdMS_TO_TICKS(kPollMs) : 1);
  }
}

void Input::configure(bool invert, uint8_t transitionsPerStep) {
  const uint8_t perStep = transitionsPerStep == 1 || transitionsPerStep == 4 ? transitionsPerStep : 2;
  portENTER_CRITICAL(&encoderMux);
  invert_ = invert;
  transitionsPerStep_ = perStep;
  decoder.begin(readEncoder(), transitionsPerStep_, millis());
  stepper_.reset(decoder.detent());
  portEXIT_CRITICAL(&encoderMux);
}

void Input::emit(InputEventType type) {
  if (eventQueue_ == nullptr) {
    return;
  }
  const InputEvent event{type, millis()};
  xQueueSend(eventQueue_, &event, 0);
}

void Input::pollButton(Button& button, uint32_t now, encoder::PushGuard* guard) {
  const bool pressed = digitalRead(button.pin) == LOW;
  if (pressed != button.pressed && now - button.changedAt >= kDebounceMs) {
    button.pressed = pressed;
    button.changedAt = now;
    if (pressed) {
      button.pressedAt = now;
      button.longFired = false;
      // A nudge while turning (the knob pushed sideways) is no click.
      button.ignored = guard != nullptr && !guard->press(now);
    } else {
      if (guard != nullptr) guard->release(now);
      const bool nudge = button.ignored && !guard->stillClick();
      if (!button.longFired && !nudge) emit(button.click);
    }
  }
  const bool nudge = button.ignored && !guard->stillClick();
  if (button.pressed && !button.longFired && !nudge && now - button.pressedAt >= kLongPressMs) {
    button.longFired = true;
    emit(button.longPress);
  }
}

void Input::poll() {
  const uint32_t now = millis();
  portENTER_CRITICAL(&encoderMux);
  const uint32_t changedMs = decoder.changedMs();
  int32_t steps = stepper_.take(decoder.detent(), changedMs, now);
  const bool invert = invert_;
  portEXIT_CRITICAL(&encoderMux);

  // Steps first, then the buttons, in the order they happened.
  steps = guard_.filter(steps, changedMs);
  if (invert) steps = -steps;
  for (; steps > 0; --steps) emit(InputEventType::kRotateClockwise);
  for (; steps < 0; ++steps) emit(InputEventType::kRotateCounterClockwise);

  pollButton(primary_, now, &guard_);
  pollButton(back_, now, nullptr);  // the side button is not on the knob
}
