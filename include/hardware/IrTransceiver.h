#pragma once

#include <Arduino.h>

#include "lab/IrCodec.h"

// Infrared receiver (GPIO1, demodulated, active low) and LED (GPIO2).
//
// Receiving: a GPIO interrupt timestamps every edge; a gap of 15 ms ends the
// frame, which tick() hands to the decoder.  RMT is not used, so nothing
// competes with the WS2812 LED driver.
//
// Sending: only a frame that was decoded (see IrCodec.h), modulated with a
// LEDC carrier.  Each call sends one button press, after the user confirmed
// it on screen; there is no code list and no repetition loop.
class IrTransceiver {
 public:
  bool startReceiving();
  void stopReceiving();
  bool receiving() const { return receiving_; }
  // Call every frame: decodes a finished capture.  True when a new frame
  // (decoded or not) is available through last().
  bool tick();

  struct Capture {
    ir::Frame frame;
    uint16_t pulses[ir::kMaxPulses]{};
    uint16_t count{0};
    uint32_t at{0};
  };
  const Capture& last() const { return last_; }
  uint32_t framesSeen() const { return framesSeen_; }

  // Sends `frame` (blocks for the frame time, about 70 ms; 3 x 45 ms for
  // Sony).  False when the frame cannot be encoded.
  bool send(const ir::Frame& frame);

 private:
  static void IRAM_ATTR onEdge(void* arg);
  void IRAM_ATTR edge();

  volatile uint32_t lastEdgeUs_{0};
  volatile uint16_t edgeCount_{0};
  volatile bool overflow_{false};
  uint16_t durations_[ir::kMaxPulses]{};
  bool receiving_{false};
  Capture last_;
  uint32_t framesSeen_{0};
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
};
