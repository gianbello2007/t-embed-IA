#pragma once

#include "core/App.h"
#include "ui/ListView.h"

// Live system information (memory, storage, power, network, buses, boot and
// stability) plus two actions: save the diagnostic report to the MicroSD and
// restart (which also leaves safe mode).
class SystemApp : public App {
 public:
  const char* name() const override { return "Sistema"; }
  const char* summary() const override { return "Bateria, memória e diagnóstico"; }
  Icon icon() const override { return Icon::kSystem; }
  void onEnter() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return list_.animating(); }

 private:
  void activate(uint16_t index);

  ListView list_;
  bool confirmRestart_{false};
  uint32_t lastRefresh_{0};
  uint32_t restartAt_{0};
};
