#pragma once

#include <Arduino.h>

#include "agent/ReminderBook.h"

class TimeService;

// Timers and reminders of the board: keeps the book in NVS (they survive a
// restart, except timers started before the clock was set) and hands over
// the ones that are due.  UI task only.
class ReminderService {
 public:
  void begin(const TimeService& clock);
  void tick();

  // Ids are 0 when the book is full.
  uint16_t addIn(uint32_t seconds, const char* text);
  uint16_t addAt(uint32_t due, agent::Repeat repeat, const char* text);
  bool remove(uint16_t id);
  const PVector<agent::Reminder>& all() const { return book_.all(); }
  const agent::Reminder* find(uint16_t id) const;
  void whenLabel(const agent::Reminder& reminder, char* out, size_t size) const;

  // The one that is ringing: stays until dismissed.
  bool ringing() const { return ringing_; }
  const agent::Reminder& current() const { return current_; }
  void dismiss() { ringing_ = false; }
  uint32_t revision() const { return revision_; }  // grows with every change

  uint32_t now() const;  // unix seconds, 0 while the clock is not set
  static uint32_t uptime();

 private:
  void changed();

  const TimeService* clock_{nullptr};
  agent::ReminderBook book_;
  agent::Reminder current_;
  bool ringing_{false};
  bool synced_{false};
  uint32_t lastTick_{0};
  uint32_t revision_{0};
};
