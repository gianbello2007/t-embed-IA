#pragma once

#include <time.h>

#include <cstddef>
#include <cstdint>

#include "core/Psram.h"

// Timers and reminders, without hardware (services/ReminderService.h keeps
// them in NVS and rings).  Pure logic, tested on the host.
//
// The board has no clock battery: until the time comes from the internet a
// timer counts from the uptime, and synced() moves it to the real clock.
namespace agent {

enum class Repeat : uint8_t { kNone, kDaily, kWeekdays, kWeekly };

struct Reminder {
  uint16_t id{0};
  uint32_t due{0};  // unix seconds, or seconds of uptime
  bool uptime{false};
  Repeat repeat{Repeat::kNone};
  PString text;
};

class ReminderBook {
 public:
  static constexpr size_t kMax = 20;
  static constexpr size_t kMaxText = 80;

  // `now` is unix time (0 while the clock is not set), `uptime` seconds.
  // Returns the id, 0 when the book is full.
  uint16_t addIn(uint32_t seconds, const char* text, uint32_t now, uint32_t uptime);
  uint16_t addAt(uint32_t due, Repeat repeat, const char* text);
  bool remove(uint16_t id);
  // Timers started before the clock was known move to it.  True when any did.
  bool synced(uint32_t now, uint32_t uptime);
  // The next one that is due: taken out, or moved on when it repeats.
  bool takeDue(uint32_t now, uint32_t uptime, Reminder& out);
  // Seconds until `reminder`, 0 when it is due or cannot be known yet.
  static uint32_t secondsLeft(const Reminder& reminder, uint32_t now, uint32_t uptime);

  const PVector<Reminder>& all() const { return list_; }  // soonest first
  void save(PString& out) const;  // one line each; uptime timers are left out
  void load(const char* text);

  // "18:30" (the next time it happens), "2026-12-31 18:30" (or with a T).
  // 0 when it cannot be read or, with a date, when it has passed.
  static uint32_t parseWhen(const char* text, uint32_t now);
  static bool parseRepeat(const char* text, Repeat& out);  // "nao", "diario", "dias_uteis", "semanal"
  static const char* repeatLabel(Repeat repeat);
  // "em 5 min", "hoje 18:30", "amanhã 07:00", "03/01 09:00".
  static void whenLabel(const Reminder& reminder, uint32_t now, uint32_t uptime, char* out, size_t size);

 private:
  uint16_t insert(Reminder&& reminder);
  static uint32_t nextTime(uint32_t due, Repeat repeat, uint32_t now);

  PVector<Reminder> list_;
  uint16_t lastId_{0};
};

}  // namespace agent
