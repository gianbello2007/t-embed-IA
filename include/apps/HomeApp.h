#pragma once

#include "core/App.h"
#include "ui/Mascot.h"

// Home screen: greeting, mascot, one line of status and the app dock.
//
//   rotate move · press open · user button first app
class HomeApp : public App {
 public:
  static constexpr uint8_t kMaxApps = 13;

  void add(App* app);
  const char* name() const override { return "Início"; }
  const char* title() const override;  // the date, in the status bar
  Icon icon() const override { return Icon::kAi; }
  bool showStatusBar() const override { return !booting_; }
  void onEnter() override;
  void onResume() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  void drawBoot(Gfx& gfx, uint32_t elapsed);
  void drawGreeting(Gfx& gfx);
  void drawDock(Gfx& gfx);
  // What deserves attention first, or a greeting when all is well.
  const char* statusLine(uint16_t& dot) const;

  App* apps_[kMaxApps]{};
  uint8_t count_{0};
  uint8_t selected_{0};
  float position_{0};
  float nudge_{0};
  uint32_t lastStep_{0};
  uint32_t bootStart_{0};
  bool booting_{true};
  Mascot mascot_;
  mutable char title_[48]{};
};
