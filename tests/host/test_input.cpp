// Host tests: rotary encoder decoding (hardware/EncoderLogic.h), including
// the signals of a worn encoder that used to turn one click into several
// steps.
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
      count(stepper.take(decoder.detent(), decoder.changedMs(), now));
    }
  }
  void count(int32_t steps) {
    total += steps;
    events += steps < 0 ? -steps : steps;
  }
  // The knob rests: the main loop keeps polling.
  void rest(uint32_t ms = 50) {
    for (uint32_t i = 0; i < ms; ++i) {
      ++now;
      count(stepper.take(decoder.detent(), decoder.changedMs(), now));
    }
  }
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

static void testLeftoverTransitionDoesNotShift() {
  // An impossible jump in the middle leaves the raw counter odd; the next
  // detent snaps it back, so later clicks are still one step each.
  Knob knob;
  knob.feed({1, 2, 0});  // 1 -> 2 is impossible (both pins changed)
  knob.rest();
  const int32_t afterGlitch = knob.total;
  CHECK(afterGlitch == 0 || afterGlitch == 1);
  bool atZero = true;  // the knob now rests at state 0
  for (int i = 0; i < 5; ++i) {
    if (atZero) {
      knob.feed({2, 3});
    } else {
      knob.feed({1, 0});
    }
    atZero = !atZero;
    knob.rest(20);
  }
  CHECK(knob.total == afterGlitch + 5);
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
  // 4 transitions per step: one step every two clicks, counted at state 3.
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
  testLeftoverTransitionDoesNotShift();
  testFastSpin();
  testHighSensitivity();
  testLowSensitivity();
  testInvalidSensitivityAndClockWrap();
  testTransitionTable();
  if (failures != 0) {
    std::fprintf(stderr, "input: %d falha(s)\n", failures);
    return 1;
  }
  std::printf("input: ok\n");
  return 0;
}
