#include "hardware/Input.h"

#include "BoardPins.h"
#include "hardware/EncoderLogic.h"

namespace {
constexpr uint32_t kLongPressMs = 600;
constexpr uint32_t kDebounceMs = 25;
// A press of the encoder button this soon after a turn step is ignored: a
// worn knob closes the switch when pushed sideways while turning.
constexpr uint32_t kTurnGuardMs = 150;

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
}

void Input::configure(bool invert, uint8_t transitionsPerStep) {
  invert_ = invert;
  transitionsPerStep_ = transitionsPerStep == 1 || transitionsPerStep == 4 ? transitionsPerStep : 2;
  portENTER_CRITICAL(&encoderMux);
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

void Input::pollButton(Button& button, uint32_t now, uint32_t guardUntil) {
  const bool pressed = digitalRead(button.pin) == LOW;
  if (pressed != button.pressed && now - button.changedAt >= kDebounceMs) {
    button.pressed = pressed;
    button.changedAt = now;
    if (pressed) {
      button.pressedAt = now;
      button.longFired = false;
      // Pressed right after a turn step: the knob was pushed while turning.
      button.ignored = static_cast<int32_t>(guardUntil - now) > 0;
    } else if (!button.longFired && !button.ignored) {
      emit(button.click);
    }
  }
  if (button.pressed && !button.longFired && !button.ignored && now - button.pressedAt >= kLongPressMs) {
    button.longFired = true;
    emit(button.longPress);
  }
}

void Input::poll() {
  const uint32_t now = millis();
  portENTER_CRITICAL(&encoderMux);
  const int32_t detent = decoder.detent();
  const uint32_t changedMs = decoder.changedMs();
  portEXIT_CRITICAL(&encoderMux);
  int32_t steps = stepper_.take(detent, changedMs, now);
  if (steps != 0) lastTurnMs_ = now;
  if (invert_) steps = -steps;
  for (; steps > 0; --steps) emit(InputEventType::kRotateClockwise);
  for (; steps < 0; ++steps) emit(InputEventType::kRotateCounterClockwise);

  pollButton(primary_, now, lastTurnMs_ + kTurnGuardMs);
  pollButton(back_, now, now);  // the side button is not on the knob
}
