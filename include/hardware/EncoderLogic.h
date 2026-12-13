#pragma once

#include <stdint.h>

// Rotary encoder decoding (pure logic, no Arduino; tested on the computer by
// tests/host/test_input.cpp).  Header-only so the GPIO interrupt calls it
// inline.
//
// The T-Embed's encoder is known to "multiply" turns once it wears: one
// click to the side produces two or three steps, sometimes one back.  Worn
// contacts chatter while they change and while the knob rests between two
// positions, and a counter that turns every N transitions into a step fires
// on that chatter.  Two rules stop it:
//
//  1. Decoder: a step exists only at a detent, the mechanical rest position
//     (both contacts open or both closed when there are 2 transitions per
//     detent).  Transitions in between only move a raw counter; arriving at
//     a detent sets the absolute detent index and snaps the raw counter to
//     it, so an odd transition left over by a missed edge cannot shift the
//     next steps.  Chatter around a detent leaves the same index.
//  2. Stepper: the main loop reports a single detent of change only after the
//     index has been still for kSettleMs, so a bounce that touches the next
//     detent and comes back (+1, -1) reports nothing.  A fast spin is not
//     delayed: from two detents of difference on, all but the last are
//     reported at once.
namespace encoder {

constexpr uint32_t kSettleMs = 6;

// Quadrature state (A << 1 | B): +1 for one direction, -1 for the other, 0
// for no change or an impossible jump (an edge was missed; the direction is
// unknown, so it does not count).
inline int8_t transition(uint8_t from, uint8_t to) {
  static const int8_t kTable[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  return kTable[((from & 3) << 2) | (to & 3)];
}

class Decoder {
 public:
  // transitionsPerDetent: 1, 2 (the T-Embed) or 4; anything else means 2.
  void begin(uint8_t state, uint8_t transitionsPerDetent, uint32_t nowMs) {
    perDetent_ = transitionsPerDetent == 1 || transitionsPerDetent == 4 ? transitionsPerDetent : 2;
    state_ = state & 3;
    raw_ = detent_ * perDetent_;
    changedMs_ = nowMs;
  }

  // From the interrupt, with both pins read after the edge.
  void update(uint8_t state, uint32_t nowMs) {
    state &= 3;
    if (state == state_) return;
    raw_ += transition(state_, state);
    state_ = state;
    if (!isDetent(state)) return;
    // Snap to the nearest detent.  Exactly half way (two edges missed) gives
    // no direction: stay where we were.
    const int32_t base = floorDiv(raw_, perDetent_);
    const int32_t remainder = raw_ - base * perDetent_;
    int32_t next = detent_;
    if (remainder * 2 < perDetent_) {
      next = base;
    } else if (remainder * 2 > perDetent_) {
      next = base + 1;
    }
    raw_ = next * perDetent_;
    if (next != detent_) {
      detent_ = next;
      changedMs_ = nowMs;
    }
  }

  int32_t detent() const { return detent_; }
  uint32_t changedMs() const { return changedMs_; }
  uint8_t perDetent() const { return perDetent_; }

 private:
  bool isDetent(uint8_t state) const {
    if (perDetent_ == 1) return true;
    if (perDetent_ == 4) return state == 3;  // both contacts open (pull-ups): rest
    return state == 0 || state == 3;
  }
  static int32_t floorDiv(int32_t value, int32_t divisor) {
    int32_t quotient = value / divisor;
    if ((value % divisor != 0) && ((value < 0) != (divisor < 0))) --quotient;
    return quotient;
  }

  uint8_t state_{3};
  uint8_t perDetent_{2};
  int32_t raw_{0};
  int32_t detent_{0};
  uint32_t changedMs_{0};
};

class Stepper {
 public:
  // Steps to report now (positive or negative), given the decoder's detent
  // index and when it last changed.
  int32_t take(int32_t detent, uint32_t changedMs, uint32_t nowMs) {
    const int32_t delta = detent - reported_;
    if (delta == 0) return 0;
    if (nowMs - changedMs >= kSettleMs) {
      reported_ = detent;
      return delta;
    }
    if (delta >= 2 || delta <= -2) {
      const int32_t now = delta > 0 ? delta - 1 : delta + 1;
      reported_ += now;
      return now;
    }
    return 0;
  }
  // After a change of sensitivity: what the decoder holds now is the origin.
  void reset(int32_t detent) { reported_ = detent; }

 private:
  int32_t reported_{0};
};

}  // namespace encoder
