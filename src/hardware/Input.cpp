#include "hardware/Input.h"

#include "BoardPins.h"

namespace {
constexpr uint32_t kLongPressMs = 600;
constexpr uint32_t kDebounceMs = 25;

// Quadrature decoder: index = (previous state << 2) | current state.
constexpr int8_t kTransitions[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};

volatile int32_t encoderCount = 0;
volatile uint8_t encoderState = 0;
portMUX_TYPE encoderMux = portMUX_INITIALIZER_UNLOCKED;

void IRAM_ATTR onEncoderEdge() {
  portENTER_CRITICAL_ISR(&encoderMux);
  const uint8_t current = (gpio_get_level(pins::kEncoderA) << 1) | gpio_get_level(pins::kEncoderB);
  encoderCount += kTransitions[(encoderState << 2) | current];
  encoderState = current;
  portEXIT_CRITICAL_ISR(&encoderMux);
}
}  // namespace

void Input::begin(QueueHandle_t eventQueue) {
  eventQueue_ = eventQueue;
  pinMode(pins::kEncoderA, INPUT_PULLUP);
  pinMode(pins::kEncoderB, INPUT_PULLUP);
  pinMode(pins::kEncoderButton, INPUT_PULLUP);
  pinMode(pins::kUserButton, INPUT_PULLUP);
  encoderState = (digitalRead(pins::kEncoderA) << 1) | digitalRead(pins::kEncoderB);
  attachInterrupt(digitalPinToInterrupt(pins::kEncoderA), onEncoderEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(pins::kEncoderB), onEncoderEdge, CHANGE);

  primary_ = {pins::kEncoderButton, false, false, 0, 0, InputEventType::kPrimaryClick,
              InputEventType::kPrimaryLongPress};
  back_ = {pins::kUserButton, false, false, 0, 0, InputEventType::kBackClick,
           InputEventType::kBackLongPress};
}

void Input::configure(bool invert, uint8_t transitionsPerStep) {
  invert_ = invert;
  transitionsPerStep_ = transitionsPerStep == 1 || transitionsPerStep == 4 ? transitionsPerStep : 2;
}

void Input::emit(InputEventType type) {
  if (eventQueue_ == nullptr) {
    return;
  }
  const InputEvent event{type, millis()};
  xQueueSend(eventQueue_, &event, 0);
}

void Input::pollButton(Button& button, uint32_t now) {
  const bool pressed = digitalRead(button.pin) == LOW;
  if (pressed != button.pressed && now - button.changedAt >= kDebounceMs) {
    button.pressed = pressed;
    button.changedAt = now;
    if (pressed) {
      button.pressedAt = now;
      button.longFired = false;
    } else if (!button.longFired) {
      emit(button.click);
    }
  }
  if (button.pressed && !button.longFired && now - button.pressedAt >= kLongPressMs) {
    button.longFired = true;
    emit(button.longPress);
  }
}

void Input::poll() {
  portENTER_CRITICAL(&encoderMux);
  const int32_t delta = encoderCount;
  encoderCount = 0;
  portEXIT_CRITICAL(&encoderMux);
  pending_ += invert_ ? -delta : delta;
  while (pending_ >= transitionsPerStep_) {
    pending_ -= transitionsPerStep_;
    emit(InputEventType::kRotateClockwise);
  }
  while (pending_ <= -static_cast<int32_t>(transitionsPerStep_)) {
    pending_ += transitionsPerStep_;
    emit(InputEventType::kRotateCounterClockwise);
  }

  const uint32_t now = millis();
  pollButton(primary_, now);
  pollButton(back_, now);
}
