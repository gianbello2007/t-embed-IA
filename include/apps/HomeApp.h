#pragma once

#include "core/App.h"

// Home screen: clock, date, live status and the app carousel.
class HomeApp : public App {
 public:
  static constexpr uint8_t kMaxApps = 12;

  void add(App* app);
  const char* name() const override { return "Início"; }
  const char* title() const override { return ""; }
  Icon icon() const override { return Icon::kAi; }
  void onEnter() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  void drawBoot(Gfx& gfx, float t);

  App* apps_[kMaxApps]{};
  uint8_t count_{0};
  uint8_t selected_{0};
  float position_{0};
  uint32_t lastStep_{0};
  uint32_t bootStart_{0};
  bool booting_{true};
};
