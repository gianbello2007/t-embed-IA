// Host tests: rotary encoder decoding (hardware/EncoderLogic.h), including
// the signals of a worn encoder that used to turn one click into several
// steps, and the knob's own button (nudges while turning, the push moving
// the contacts).
#include <cstdio>
#include <initializer_list>

#include "hardware/EncoderLogic.h"

static int failures = 0;
#define CHECK(cond)                                                           \
  do {                                                                        \
    if (!(cond)) {                                                            \
      std::fprintf(stderr, "%s:%d: falhou: %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                             \
    }                                                                         \
  } while (0)

// States are (A << 1) | B.  With pull-ups the knob rests at 3 (both open) or
// 0 (both closed); one click forward is 3 -> 1 -> 0 or 0 -> 2 -> 3.
struct Knob {
  encoder::Decoder decoder;
  encoder::Stepper stepper;
  encoder::PushGuard guard;
  uint32_t now{1000};
  int32_t total{0};   // net steps
  int32_t events{0};  // steps reported in either direction (what the UI sees)

  explicit Knob(uint8_t perDetent = 2, uint8_t start = 3) {
    decoder.begin(start, perDetent, now);
    stepper.reset(decoder.detent());
  }
  // Feeds states 1 ms apart, polling the stepper after each, like the
  // interrupt and the main loop.
  void feed(std::initializer_list<uint8_t> states, uint32_t gapMs = 1) {
    for (uint8_t state : states) {
      now += gapMs;
      decoder.update(state, now);
      poll();
    }
  }
  // What the input task does on each wake.
  void poll() { count(guard.filter(stepper.take(decoder.detent(), decoder.changedMs(), now), decoder.changedMs())); }
  void count(int32_t steps) {
    total += steps;
    events += steps < 0 ? -steps : steps;
  }
  // The knob rests: the main loop keeps polling.
  void rest(uint32_t ms = 50) {
    for (uint32_t i = 0; i < ms; ++i) {
      ++now;
      poll();
    }
  }
  // The knob's button, as the input task reads it (debounced).
  bool press() { return guard.press(now); }
  void release() { guard.release(now); }
};

static void testCleanClicks() {
  Knob knob;
  knob.feed({1, 0});
  knob.rest();
  CHECK(knob.total == 1);
  knob.feed({2, 3});
  knob.rest();
  CHECK(knob.total == 2);
  // Back the other way.
  knob.feed({2, 0, 1, 3});
  knob.rest();
  CHECK(knob.total == 0);
}

static void testChatterAtRest() {
  // A worn contact flickering while the knob sits still.
  Knob knob;
  knob.feed({1, 3, 1, 3, 2, 3, 2, 3, 1, 3});
  knob.rest();
  CHECK(knob.total == 0);
  CHECK(knob.events == 0);
  CHECK(knob.decoder.detent() == 0);
}

static void testBounceOnArrival() {
  // One click whose contacts bounce as they land: it touches the next detent,
  // falls back all the way, then lands for good.  Old counter: 3 steps.
  Knob knob;
  knob.feed({1, 0, 1, 3, 1, 0, 1, 0, 1, 0});
  knob.rest();
  CHECK(knob.total == 1);
  CHECK(knob.events == 1);
}

static void testBounceBetweenDetents() {
  // Chatter half way through the click (the classic "multiplied" turn).
  Knob knob;
  knob.feed({1, 3, 1, 3, 1, 0, 2, 0, 2, 0});
  knob.rest();
  CHECK(knob.total == 1);
  CHECK(knob.events == 1);
}

static void testMissedEdge() {
  // Edge lost: 3 -> 0 directly.  The direction is unknown; no step rather
  // than a wrong one, and the next click counts normally.
  Knob knob;
  knob.feed({0});
  knob.rest();
  CHECK(knob.total == 0);
  knob.feed({2, 3});
  knob.rest();
  CHECK(knob.total == 1);
}

static void testLeftoverDroppedAtRest() {
  // Half a click, then the knob rests between positions.  After kRestMs the
  // half click is forgotten: a contact flickering there does not finish it.
  // (Without the rest rule, the first flicker completed a step.)
  Knob knob;
  knob.feed({1});
  knob.rest(encoder::kRestMs + 20);
  knob.feed({0, 1, 0, 1, 0, 1});
  knob.rest();
  CHECK(knob.total == 0);
  CHECK(knob.events == 0);
  // A real click from there still counts once.
  knob.feed({0, 2});
  knob.rest();
  CHECK(knob.total == 1);
}

static void testRestingBetweenPositions() {
  // A worn detent lets the knob rest half way (state 1) and both contacts
  // flicker.  Old decoder: a step back and forth on every flicker.
  Knob knob;
  knob.feed({1});
  knob.rest(encoder::kRestMs + 20);
  for (int i = 0; i < 10; ++i) knob.feed({0, 1, 3, 1}, 10);
  knob.rest();
  CHECK(knob.total == 0);
  CHECK(knob.events == 0);
}

static void testPauseInsideAClick() {
  // A click taken very slowly, stopping half way for longer than kRestMs:
  // the step moves to the next transition; it is never doubled.
  Knob knob;
  knob.feed({1});
  knob.rest(encoder::kRestMs + 20);
  knob.feed({0});
  knob.rest();
  CHECK(knob.total == 0);
  knob.feed({2});
  knob.rest();
  CHECK(knob.total == 1);
  knob.feed({3, 1, 0});
  knob.rest();
  CHECK(knob.total == 2);
}

static void testFastSpin() {
  // Ten clicks in 20 ms: nothing is lost, and the steps come out while
  // spinning (all but the last), not only at the end.
  Knob knob;
  int32_t duringSpin = 0;
  for (int i = 0; i < 5; ++i) {
    knob.feed({1, 0, 2, 3});
    duringSpin = knob.total;
  }
  CHECK(duringSpin == 9);
  knob.rest();
  CHECK(knob.total == 10);
  for (int i = 0; i < 5; ++i) knob.feed({2, 0, 1, 3});
  knob.rest();
  CHECK(knob.total == 0);
}

static void testHighSensitivity() {
  // 1 transition per step: two steps per click, chatter still filtered.
  Knob knob(1);
  knob.feed({1, 0});
  knob.rest();
  CHECK(knob.total == 2);
  knob.feed({2, 0, 2, 0});
  knob.rest();
  CHECK(knob.total == 2);
  CHECK(knob.events == 2);
}

static void testLowSensitivity() {
  // 4 transitions per step: one step every two clicks.
  Knob knob(4);
  knob.feed({1, 0});
  knob.rest();
  CHECK(knob.total == 0);
  knob.feed({2, 3});
  knob.rest();
  CHECK(knob.total == 1);
  knob.feed({1, 0, 1, 0, 2, 3});
  knob.rest();
  CHECK(knob.total == 2);
}

static void testInvalidSensitivityAndClockWrap() {
  encoder::Decoder decoder;
  decoder.begin(3, 3, 0);
  CHECK(decoder.perDetent() == 2);
  // millis() wraps after 49 days: the settle test uses unsigned differences.
  Knob knob;
  knob.now = 0xFFFFFFF0u;
  knob.decoder.begin(3, 2, knob.now);
  knob.stepper.reset(knob.decoder.detent());
  knob.feed({1, 0});
  knob.rest(40);
  CHECK(knob.total == 1);
}

static void testNudgeWhileTurning() {
  // Turning, the knob is pushed sideways and closes the switch 40 ms after a
  // step: no click, and the turn keeps counting during the nudge.
  Knob knob;
  knob.feed({1, 0});
  knob.rest(40);
  CHECK(knob.total == 1);
  CHECK(!knob.press());
  knob.feed({2, 3});
  knob.rest(20);
  knob.release();
  knob.rest();
  CHECK(knob.total == 2);
}

static void testQuickClickAfterTurn() {
  // Writing fast: turn, and click 100 ms after the step.  It is refused at
  // first, and is a click because the knob stays put until it is let go.
  Knob knob;
  knob.feed({1, 0});
  knob.rest(100);
  CHECK(!knob.press());
  CHECK(knob.guard.stillClick());
  knob.rest(60);
  CHECK(knob.guard.stillClick());
  knob.release();
  CHECK(knob.total == 1);
  // The same press while the knob goes on turning is a nudge.
  knob.rest(300);
  knob.feed({2, 3});
  knob.rest(100);
  CHECK(!knob.press());
  knob.feed({1, 0});
  knob.rest(20);
  CHECK(!knob.guard.stillClick());
  knob.release();
  CHECK(knob.total == 3);
  // 40 ms after a step there is no doubt, and an old doubt does not linger.
  knob.rest(20);
  CHECK(!knob.press());
  CHECK(!knob.guard.stillClick());
  knob.release();
}

static void testDeliberateClickAfterTurn() {
  // Deliberate clicks come 285 ms or more after the last step.
  Knob knob;
  knob.feed({1, 0});
  knob.rest(300);
  CHECK(knob.press());
  knob.rest(80);
  knob.release();
  knob.rest();
  CHECK(knob.total == 1);
}

static void testPushMovesTheContacts() {
  // Pressing the shaft jostles A/B and completes a "step": it must not move
  // the selection, nor arm the turn guard.
  Knob knob;
  knob.rest(500);
  CHECK(knob.press());
  knob.feed({1, 0}, 2);  // during the press
  knob.rest(60);
  knob.release();
  knob.feed({1, 3}, 2);  // the shaft springs back on release
  knob.rest();
  CHECK(knob.total == 0);
  CHECK(knob.events == 0);
  // Clicking again right away is still a click (no turn was counted).
  CHECK(knob.press());
  knob.release();
}

static void testStepSettlingWhenPressed() {
  // The contacts moved a few ms before the switch closed: the step was still
  // settling when the press was read.  It is the push, not a turn.
  Knob knob;
  knob.rest(500);
  knob.feed({1, 0});  // completes at now; reported only after kSettleMs
  knob.now += 3;
  CHECK(knob.press());
  knob.rest(100);
  knob.release();
  knob.rest();
  CHECK(knob.total == 0);
}

static void testStepSettlingWhenReleased() {
  // Letting go, the contacts moved a few ms before the switch opened: the
  // step completed while held but is reported after the release.
  Knob knob;
  knob.rest(500);
  CHECK(knob.press());
  knob.rest(200);
  knob.feed({1, 0});
  knob.now += 3;
  knob.release();
  knob.rest();
  CHECK(knob.total == 0);
}

static void testTurningAfterRelease() {
  // Turning again once the release has settled counts normally; holding the
  // knob down and turning does not count.
  Knob knob;
  knob.rest(500);
  CHECK(knob.press());
  knob.rest(200);
  knob.feed({1, 0}, 10);  // turned while held
  knob.rest(20);
  CHECK(knob.total == 0);
  knob.release();
  knob.rest(encoder::kReleaseGraceMs + 10);
  knob.feed({2, 3});
  knob.rest();
  CHECK(knob.total == 1);
}

static void testGuardClockWrap() {
  // millis() wraps after 49 days: the guard compares with signed/unsigned
  // differences, never with absolute times.
  Knob knob;
  knob.now = 0xFFFFFF00u;
  knob.decoder.begin(3, 2, knob.now);
  knob.stepper.reset(knob.decoder.detent());
  knob.feed({1, 0});
  knob.rest(40);
  CHECK(knob.total == 1);
  CHECK(!knob.press());  // 40 ms after a step, across the wrap
  knob.release();
  knob.rest(300);
  CHECK(knob.press());
  knob.feed({2, 3}, 2);
  knob.rest(40);
  knob.release();
  knob.rest();
  CHECK(knob.total == 1);
}

static void testTransitionTable() {
  // Every single-pin change counts once, in a consistent direction; no
  // change and both-pin changes count zero.
  int forward = 0;
  int backward = 0;
  for (uint8_t from = 0; from < 4; ++from) {
    for (uint8_t to = 0; to < 4; ++to) {
      const int8_t t = encoder::transition(from, to);
      const uint8_t changed = from ^ to;
      if (changed == 1 || changed == 2) {
        CHECK(t == 1 || t == -1);
        CHECK(encoder::transition(to, from) == -t);
        (t > 0 ? forward : backward)++;
      } else {
        CHECK(t == 0);
      }
    }
  }
  CHECK(forward == 4 && backward == 4);
}

int main() {
  testCleanClicks();
  testChatterAtRest();
  testBounceOnArrival();
  testBounceBetweenDetents();
  testMissedEdge();
  testLeftoverDroppedAtRest();
  testRestingBetweenPositions();
  testPauseInsideAClick();
  testFastSpin();
  testHighSensitivity();
  testLowSensitivity();
  testInvalidSensitivityAndClockWrap();
  testNudgeWhileTurning();
  testQuickClickAfterTurn();
  testDeliberateClickAfterTurn();
  testPushMovesTheContacts();
  testStepSettlingWhenPressed();
  testStepSettlingWhenReleased();
  testTurningAfterRelease();
  testGuardClockWrap();
  testTransitionTable();
  if (failures != 0) {
    std::fprintf(stderr, "input: %d falha(s)\n", failures);
    return 1;
  }
  std::printf("input: ok\n");
  return 0;
}
