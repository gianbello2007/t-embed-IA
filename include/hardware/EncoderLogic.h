#pragma once

#include <stdint.h>

// Rotary encoder decoding (pure logic, no Arduino; tested on the computer by
// tests/host/test_input.cpp).  Header-only so the GPIO interrupt calls it
// inline.
//
// The T-Embed's encoder is known to "multiply" turns once it wears: one
// click to the side produces two or three steps, sometimes one back.  Worn
// contacts chatter while they change and while the knob rests, a worn detent
// may let the knob rest between two contact positions, and pushing the shaft
// moves the contacts.  Three rules stop it:
//
//  1. Decoder: transitions are counted from where the knob rests, and a step
//     needs a full detent of them (2 on the T-Embed) in the same direction.
//     Once the knob has been still for kRestMs, the transitions left over
//     are dropped and the resting position becomes the new origin, so a
//     contact flickering at rest (or two contacts, when the knob rests
//     between positions) never completes a step.
//  2. Stepper: the input task reports a single step only after the count has
//     been still for kSettleMs, so a bounce that completes a step and comes
//     back (+1, -1) reports nothing.  A fast spin is not delayed: from two
//     steps of difference on, all but the last are reported at once.
//  3. PushGuard: the knob is also the main button.  A press right after a
//     step is the knob being pushed sideways while turning: no click.  A
//     little later it may be someone writing fast, so it is a click unless
//     the knob goes on turning before it is let go.  A
//     deliberate press moves the contacts: no step while it is held, nor
//     right after it is let go.
//
// The rest decay and the push rules follow what the Flipper Zero ESP32 port
// (Sor3nt/Flipper-Zero-ESP32-Port) measured on this board; the code here is
// written for this project.
namespace encoder {

constexpr uint32_t kSettleMs = 6;
// Still this long: the knob is at rest and partial counts are dropped.
constexpr uint32_t kRestMs = 200;
// A press this soon after a step is a nudge while turning.  Measured on the
// T-Embed: nudges come 30 to 45 ms after the last step, deliberate clicks
// 285 ms or more.
constexpr uint32_t kNudgeMs = 80;
// From kNudgeMs to here the press is in doubt: a click if no step follows.
constexpr uint32_t kTurnGuardMs = 150;
// Steps completed this soon after a deliberate press is let go (the shaft
// springing back), or in the last moments before the release was read, are
// the shaft moving.
constexpr uint32_t kReleaseGraceMs = 30;
constexpr uint32_t kReleaseLeadMs = 10;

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
    count_ = 0;
    edgeMs_ = nowMs;
    changedMs_ = nowMs;
  }

  // From the interrupt, with both pins read after the edge.
  void update(uint8_t state, uint32_t nowMs) {
    state &= 3;
    if (state == state_) return;
    const int8_t move = transition(state_, state);
    state_ = state;
    if (move == 0) return;
    // The knob was resting: what was left of the last turn is not a step.
    if (nowMs - edgeMs_ >= kRestMs) count_ = 0;
    edgeMs_ = nowMs;
    count_ += move;
    if (count_ >= perDetent_) {
      count_ = 0;
      ++detent_;
      changedMs_ = nowMs;
    } else if (count_ <= -perDetent_) {
      count_ = 0;
      --detent_;
      changedMs_ = nowMs;
    }
  }

  // Steps completed so far (signed) and when the last one completed.
  int32_t detent() const { return detent_; }
  uint32_t changedMs() const { return changedMs_; }
  uint8_t perDetent() const { return static_cast<uint8_t>(perDetent_); }

 private:
  uint8_t state_{3};
  int8_t perDetent_{2};
  int8_t count_{0};
  int32_t detent_{0};
  uint32_t edgeMs_{0};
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

class PushGuard {
 public:
  // The knob's button closed (debounced) at nowMs.  Returns false for a
  // nudge while turning: that press gives no click and no long press, and
  // turning keeps counting.  When in doubt it also returns false and
  // stillClick() tells, until the release, whether it became a click.
  bool press(uint32_t nowMs) {
    doubt_ = false;
    if (stepped_ && nowMs - lastStepMs_ < kTurnGuardMs) {
      held_ = false;
      doubt_ = nowMs - lastStepMs_ >= kNudgeMs;
      return false;
    }
    held_ = true;
    return true;
  }

  // For a press refused in press(): the knob has not turned since.
  bool stillClick() const { return doubt_; }

  void release(uint32_t nowMs) {
    if (!held_) return;
    held_ = false;
    released_ = true;
    quietFrom_ = nowMs - kReleaseLeadMs;
  }

  // Steps the decoder completed at stepMs.  Returns the steps that count
  // (0 when they are the push itself); counted steps arm the turn guard.
  // A step still settling when a press is read falls under held_.
  int32_t filter(int32_t steps, uint32_t stepMs) {
    if (steps == 0) return 0;
    if (held_) return 0;
    // Unsigned offset: a window that survives millis() wrapping.
    if (released_ && stepMs - quietFrom_ < kReleaseLeadMs + kReleaseGraceMs) return 0;
    stepped_ = true;
    doubt_ = false;
    lastStepMs_ = stepMs;
    return steps;
  }

 private:
  bool held_{false};      // a deliberate press is down
  bool doubt_{false};     // a press soon after a step that may be a click
  bool stepped_{false};   // lastStepMs_ is valid
  bool released_{false};  // quietFrom_ is valid
  uint32_t lastStepMs_{0};
  uint32_t quietFrom_{0};
};

}  // namespace encoder
