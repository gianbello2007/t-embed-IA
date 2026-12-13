#pragma once

#include "core/App.h"
#include "ui/ListView.h"

// Live system information: memory, storage, power, network, buses.
class SystemApp : public App {
 public:
  const char* name() const override { return "Sistema"; }
  Icon icon() const override { return Icon::kSystem; }
  void onEnter() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return list_.animating(); }

 private:
  ListView list_;
};
