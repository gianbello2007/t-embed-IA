#pragma once

#include "core/App.h"
#include "ui/Mascot.h"

// A reminder or timer that is due: rings, blinks and waits for the person.
//   press: ok · rotate: choose "+5 min" · button: ok
class AlertApp : public App {
 public:
  static constexpr uint32_t kRingMs = 60000;

  // Every loop: opens the screen when a reminder is due.
  void service();

  const char* name() const override { return "Lembrete"; }
  Icon icon() const override { return Icon::kClock; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return ringingFor() < kRingMs || mascot_.animating(); }
  bool keepAwake() const override { return ringingFor() < kRingMs; }

 private:
  uint32_t ringingFor() const { return millis() - enteredAt_; }
  void silence();

  Mascot mascot_;
  uint32_t enteredAt_{0};
  uint32_t lastSound_{0};
  bool silent_{false};
  bool later_{false};  // "+5 min" chosen
};
