#pragma once

#include "core/App.h"
#include "phone/PhoneService.h"
#include "ui/Mascot.h"
#include "ui/Sheet.h"

// "Celular": turns Bluetooth on, pairs a phone and shows the connection with
// the T-Embed app (docs/PHONE_APP.md).  New phones can pair only while this
// screen is open.
//   press: turn on · hold: menu · user button: back
class PhoneApp : public App {
 public:
  const char* name() const override { return "Celular"; }
  const char* summary() const override { return "O T-Embed no seu celular"; }
  Icon icon() const override { return Icon::kPhone; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;
  // The code must stay readable while it is being typed.
  bool keepAwake() const override { return shown_ == phone::PhoneService::State::kPairing; }

 private:
  enum MenuItem : int { kTurnOff = 1, kForget, kConfirmForget, kNothing };

  void openMenu();
  void choose(int item);
  void drawCode(Gfx& gfx, uint32_t code);
  void drawConnected(Gfx& gfx);

  Mascot mascot_;
  Sheet menu_;
  phone::PhoneService::State shown_{phone::PhoneService::State::kOff};
  bool moving_{false};
  bool fast_{false};
  uint32_t drawnAt_{0};
  char problem_[64]{};
};
