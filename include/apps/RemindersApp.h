#pragma once

#include "agent/ReminderBook.h"
#include "core/App.h"
#include "ui/ListView.h"

// "Lembretes": timers and reminders, made here or asked of the AI.
//   List: press "Novo timer" · hold a reminder, then press: delete
//   Timer: rotate the minutes · press: start
class RemindersApp : public App {
 public:
  const char* name() const override { return "Lembretes"; }
  const char* summary() const override { return "Timers e avisos com hora marcada"; }
  Icon icon() const override { return Icon::kClock; }
  void onEnter() override;
  void onResume() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return list_.animating(); }

 private:
  void refresh();
  void startTimer();
  void drawTimer(Gfx& gfx);

  ListView list_;
  bool setting_{false};  // choosing the minutes of a timer
  uint16_t minutes_{10};
  int16_t confirmDelete_{-1};
  uint32_t revision_{0};
  uint32_t lastSecond_{0};
};
