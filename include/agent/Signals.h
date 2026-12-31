#pragma once

#include <Arduino.h>

#include "agent/LedShow.h"
#include "agent/Melody.h"
#include "core/Services.h"

// Lights and sounds that the AI and the reminders start and that go on by
// themselves while the interface keeps working.  UI task only.
namespace agent {

class Signals {
 public:
  void begin(Services& services) { services_ = &services; }
  void tick();

  // False while a script holds the LEDs.
  bool showLeds(const LedShow& show, uint32_t ms);
  void stopLeds();
  bool lit() const { return lit_; }

  // False (with the reason in `why`) when the speaker is taken.
  bool play(const PVector<Note>& notes, uint8_t volume, const char*& why);
  bool playSignal(const char* name, uint8_t volume);
  void stopSound();
  bool sounding() const { return sounding_; }

 private:
  bool ledsTaken() const;

  Services* services_{nullptr};
  LedShow show_;
  bool lit_{false};
  uint32_t litAt_{0};
  uint32_t litMs_{0};
  uint32_t lastFrame_{0};
  bool sounding_{false};
  PVector<int16_t> sound_;  // must stay while the speaker plays it
};

}  // namespace agent
