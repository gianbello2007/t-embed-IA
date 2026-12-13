#include "hardware/IrTransceiver.h"

#include "BoardPins.h"

namespace {
constexpr uint32_t kFrameGapUs = 15000;  // silence that ends a frame
constexpr uint32_t kMinPulseUs = 80;     // glitches shorter than this are ignored
constexpr uint8_t kLedcChannel = 6;
constexpr uint8_t kLedcBits = 8;
constexpr uint32_t kDutyOn = 85;  // ~33% of 255
}  // namespace

void IRAM_ATTR IrTransceiver::onEdge(void* arg) {
  static_cast<IrTransceiver*>(arg)->edge();
}

void IRAM_ATTR IrTransceiver::edge() {
  const uint32_t now = micros();
  portENTER_CRITICAL_ISR(&mux_);
  const uint32_t delta = now - lastEdgeUs_;
  if (edgeCount_ == 0) {
    // The first edge must be the start of a mark (receiver output falls).
    if (gpio_get_level(pins::kIrRx) == 0) {
      edgeCount_ = 1;
      lastEdgeUs_ = now;
    }
  } else if (delta >= kMinPulseUs && !overflow_) {
    const uint16_t index = edgeCount_ - 1;
    if (index < ir::kMaxPulses) {
      durations_[index] = static_cast<uint16_t>(delta > 65535 ? 65535 : delta);
      ++edgeCount_;
    } else {
      overflow_ = true;
    }
    lastEdgeUs_ = now;
  }
  portEXIT_CRITICAL_ISR(&mux_);
}

bool IrTransceiver::startReceiving() {
  if (receiving_) return true;
  pinMode(pins::kIrRx, INPUT_PULLUP);
  edgeCount_ = 0;
  overflow_ = false;
  attachInterruptArg(pins::kIrRx, onEdge, this, CHANGE);
  receiving_ = true;
  return true;
}

void IrTransceiver::stopReceiving() {
  if (!receiving_) return;
  detachInterrupt(pins::kIrRx);
  receiving_ = false;
  edgeCount_ = 0;
}

bool IrTransceiver::tick() {
  if (!receiving_) return false;
  uint16_t count = 0;
  bool ended = false;
  portENTER_CRITICAL(&mux_);
  if (edgeCount_ > 0 && micros() - lastEdgeUs_ >= kFrameGapUs) {
    count = edgeCount_ - 1;  // durations captured
    ended = true;
    if (count > 0) memcpy(last_.pulses, durations_, count * sizeof(uint16_t));
    edgeCount_ = 0;
    overflow_ = false;
  }
  portEXIT_CRITICAL(&mux_);
  if (!ended || count < 2) return false;  // a lone edge is noise

  last_.count = count;
  last_.at = millis();
  ir::decode(last_.pulses, count, last_.frame);
  ++framesSeen_;
  return true;
}

bool IrTransceiver::send(const ir::Frame& frame) {
  uint16_t train[ir::kMaxPulses];
  const size_t count = ir::encode(frame, train, ir::kMaxPulses);
  if (count == 0) return false;

  const bool wasReceiving = receiving_;
  stopReceiving();  // do not capture our own light

  ledcSetup(kLedcChannel, ir::carrierHz(frame.protocol), kLedcBits);
  ledcAttachPin(pins::kIrTx, kLedcChannel);
  ledcWrite(kLedcChannel, 0);
  const uint8_t times = ir::transmissions(frame.protocol);
  for (uint8_t t = 0; t < times; ++t) {
    const uint32_t start = micros();
    for (size_t i = 0; i < count; ++i) {
      ledcWrite(kLedcChannel, i % 2 == 0 ? kDutyOn : 0);
      const uint32_t until = micros() + train[i];
      while (static_cast<int32_t>(micros() - until) < 0) {
      }
    }
    ledcWrite(kLedcChannel, 0);
    if (t + 1 < times) {
      const uint32_t period = ir::framePeriodUs(frame.protocol);
      while (micros() - start < period) {
      }
    }
  }
  ledcDetachPin(pins::kIrTx);
  pinMode(pins::kIrTx, OUTPUT);
  digitalWrite(pins::kIrTx, LOW);  // LED off

  if (wasReceiving) startReceiving();
  return true;
}
