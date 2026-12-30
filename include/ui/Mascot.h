#pragma once

#include <Arduino.h>

#include "ui/Gfx.h"

// The little orange companion: Claude Code's terminal mascot, drawn from the
// same block pattern (18 x 10 units: body, two arms, four legs, two eyes).
//
//   ▐▛███▜▌
//  ▝▜█████▛▘
//    ▘▘ ▝▝
//
// Each screen that shows it owns a Mascot, sets the mood and calls draw();
// animating() says when it needs continuous frames, so a resting mascot
// costs nothing between blinks.
class Mascot {
 public:
  enum class Mood : uint8_t {
    kIdle,       // blinks and looks around now and then
    kWalking,    // legs move
    kThinking,   // paces, eyes up, a spark over the head
    kListening,  // arms follow the sound level (setLevel)
    kHappy,      // two jumps, then rests with smiling eyes
    kError,      // grey, crossed eyes
    kSleeping,   // eyes closed, slow breathing
  };
  static constexpr int16_t kUnitsWide = 18;
  static constexpr int16_t kUnitsHigh = 10;

  void setMood(Mood mood);  // restarts the animation only when it changes
  Mood mood() const { return mood_; }
  void play(Mood mood) {  // restarts it in any case
    mood_ = mood;
    since_ = millis();
  }
  void setLevel(float level) { level_ = constrain(level, 0.0f, 1.0f); }
  // Where the eyes point, -1 (left) .. 1 (right); used while idle.
  void lookAt(float x) { look_ = constrain(x, -1.0f, 1.0f); }

  // Centred on `cx`, feet on `ground`; `unit` is the size of one block in
  // pixels (2: 36x20, 4: 72x40, 5: 90x50).
  void draw(Gfx& gfx, int16_t cx, int16_t ground, uint8_t unit);
  bool animating() const;
  // Full-screen message with the mascot above it (empty screens, results,
  // errors).  `detail` may be nullptr and wraps to two lines.
  void scene(Gfx& gfx, const char* title, const char* detail);

 private:
  Mood mood_{Mood::kIdle};
  uint32_t since_{0};
  float level_{0};
  float look_{0};
};
