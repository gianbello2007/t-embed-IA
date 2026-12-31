#include "agent/ReminderBook.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

namespace agent {
namespace {
bool leap(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

bool validDate(int year, int month, int day) {
  static const uint8_t kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (year < 2024 || year > 2099 || month < 1 || month > 12 || day < 1) return false;
  return day <= kDays[month - 1] + (month == 2 && leap(year) ? 1 : 0);
}

struct tm localTime(uint32_t stamp) {
  const time_t t = static_cast<time_t>(stamp);
  struct tm out;
  localtime_r(&t, &out);
  return out;
}

// The same wall-clock time some days later (mktime sorts out the calendar
// and daylight saving).
uint32_t daysLater(uint32_t stamp, int days) {
  struct tm local = localTime(stamp);
  local.tm_mday += days;
  local.tm_isdst = -1;
  const time_t t = mktime(&local);
  return t > 0 ? static_cast<uint32_t>(t) : 0;
}

// One line, at most kMaxText bytes, cut between characters.
PString clean(const char* text) {
  PString out;
  for (const char* c = text; *c != '\0'; ++c) {
    const bool blank = static_cast<uint8_t>(*c) <= ' ';
    if (blank && (out.empty() || out.back() == ' ')) continue;
    out += blank ? ' ' : *c;
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  if (out.size() > ReminderBook::kMaxText) {
    size_t cut = ReminderBook::kMaxText;
    while (cut > 0 && (static_cast<uint8_t>(out[cut]) & 0xC0) == 0x80) --cut;
    out.resize(cut);
  }
  return out;
}
}  // namespace

constexpr size_t ReminderBook::kMax;
constexpr size_t ReminderBook::kMaxText;

uint16_t ReminderBook::insert(Reminder&& reminder) {
  if (list_.size() >= kMax) return 0;
  do {
    lastId_ = lastId_ >= 999 ? 1 : static_cast<uint16_t>(lastId_ + 1);
  } while (std::any_of(list_.begin(), list_.end(), [this](const Reminder& r) { return r.id == lastId_; }));
  reminder.id = lastId_;
  auto at = std::find_if(list_.begin(), list_.end(), [&](const Reminder& r) {
    return r.uptime == reminder.uptime ? r.due > reminder.due : reminder.uptime;
  });
  list_.insert(at, std::move(reminder));
  return lastId_;
}

uint16_t ReminderBook::addIn(uint32_t seconds, const char* text, uint32_t now, uint32_t uptime) {
  Reminder reminder;
  reminder.uptime = now == 0;
  reminder.due = (now == 0 ? uptime : now) + seconds;
  reminder.text = clean(text);
  return insert(std::move(reminder));
}

uint16_t ReminderBook::addAt(uint32_t due, Repeat repeat, const char* text) {
  Reminder reminder;
  reminder.due = due;
  reminder.repeat = repeat;
  reminder.text = clean(text);
  return insert(std::move(reminder));
}

bool ReminderBook::remove(uint16_t id) {
  for (size_t i = 0; i < list_.size(); ++i) {
    if (list_[i].id == id) {
      list_.erase(list_.begin() + i);
      return true;
    }
  }
  return false;
}

bool ReminderBook::synced(uint32_t now, uint32_t uptime) {
  bool moved = false;
  for (Reminder& r : list_) {
    if (!r.uptime) continue;
    r.uptime = false;
    r.due = r.due >= uptime ? now + (r.due - uptime) : now;
    moved = true;
  }
  if (moved) {
    std::sort(list_.begin(), list_.end(), [](const Reminder& a, const Reminder& b) { return a.due < b.due; });
  }
  return moved;
}

uint32_t ReminderBook::nextTime(uint32_t due, Repeat repeat, uint32_t now) {
  const int step = repeat == Repeat::kWeekly ? 7 : 1;
  // Far in the past (the board was off for long): jump close to today first.
  if (now > due + 14UL * 86400UL) {
    const uint32_t weeks = (now - due) / (7UL * 86400UL) - 1;
    due = daysLater(due, static_cast<int>(weeks * 7));
  }
  for (uint8_t guard = 0; guard < 40 && due != 0; ++guard) {
    due = daysLater(due, step);
    const int weekday = localTime(due).tm_wday;
    if (repeat == Repeat::kWeekdays && (weekday == 0 || weekday == 6)) continue;
    if (due > now) return due;
  }
  return 0;
}

bool ReminderBook::takeDue(uint32_t now, uint32_t uptime, Reminder& out) {
  for (size_t i = 0; i < list_.size(); ++i) {
    const Reminder& r = list_[i];
    if (r.uptime ? r.due > uptime : (now == 0 || r.due > now)) continue;
    out = r;
    list_.erase(list_.begin() + i);
    if (out.repeat != Repeat::kNone) {
      const uint32_t next = nextTime(out.due, out.repeat, now);
      if (next != 0) {
        Reminder again = out;
        again.due = next;
        insert(std::move(again));
      }
    }
    return true;
  }
  return false;
}

uint32_t ReminderBook::secondsLeft(const Reminder& r, uint32_t now, uint32_t uptime) {
  const uint32_t clock = r.uptime ? uptime : now;
  if (!r.uptime && now == 0) return 0;
  return r.due > clock ? r.due - clock : 0;
}

void ReminderBook::save(PString& out) const {
  out.clear();
  char head[32];
  for (const Reminder& r : list_) {
    if (r.uptime) continue;
    snprintf(head, sizeof(head), "%u %lu %u ", r.id, static_cast<unsigned long>(r.due),
             static_cast<unsigned>(r.repeat));
    out += head;
    out += r.text;
    out += '\n';
  }
}

void ReminderBook::load(const char* text) {
  list_.clear();
  lastId_ = 0;
  while (*text != '\0') {
    const size_t length = strcspn(text, "\n");
    const PString line(text, length);
    char* rest = nullptr;
    const unsigned long id = strtoul(line.c_str(), &rest, 10);
    const unsigned long due = strtoul(rest, &rest, 10);
    const unsigned long repeat = strtoul(rest, &rest, 10);
    if (id > 0 && id <= 999 && due > 0 && repeat <= static_cast<unsigned long>(Repeat::kWeekly) &&
        list_.size() < kMax) {
      Reminder r;
      r.id = static_cast<uint16_t>(id);
      r.due = static_cast<uint32_t>(due);
      r.repeat = static_cast<Repeat>(repeat);
      r.text = clean(rest);
      lastId_ = std::max(lastId_, r.id);
      list_.push_back(std::move(r));
    }
    text += length;
    if (*text == '\n') ++text;
  }
  std::sort(list_.begin(), list_.end(), [](const Reminder& a, const Reminder& b) { return a.due < b.due; });
}

uint32_t ReminderBook::parseWhen(const char* text, uint32_t now) {
  if (now == 0) return 0;
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, used = 0;
  char separator = ' ';
  struct tm local = localTime(now);
  local.tm_sec = 0;
  local.tm_isdst = -1;
  if (sscanf(text, "%4d-%2d-%2d%c%2d:%2d%n", &year, &month, &day, &separator, &hour, &minute, &used) == 6 &&
      (separator == ' ' || separator == 'T')) {
    // An optional ":00" after the minutes.
    if (text[used] != '\0' && strcmp(text + used, ":00") != 0) return 0;
    if (!validDate(year, month, day) || hour < 0 || hour > 23 || minute < 0 || minute > 59) return 0;
    local.tm_year = year - 1900;
    local.tm_mon = month - 1;
    local.tm_mday = day;
    local.tm_hour = hour;
    local.tm_min = minute;
    const time_t t = mktime(&local);
    return t > static_cast<time_t>(now) ? static_cast<uint32_t>(t) : 0;
  }
  used = 0;
  if (sscanf(text, "%2d:%2d%n", &hour, &minute, &used) == 2 && text[used] == '\0') {
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return 0;
    local.tm_hour = hour;
    local.tm_min = minute;
    const time_t t = mktime(&local);
    if (t <= 0) return 0;
    return t > static_cast<time_t>(now) ? static_cast<uint32_t>(t) : daysLater(static_cast<uint32_t>(t), 1);
  }
  return 0;
}

bool ReminderBook::parseRepeat(const char* text, Repeat& out) {
  struct Name {
    const char* text;
    Repeat repeat;
  };
  static const Name kNames[] = {{"", Repeat::kNone},
                                {"nao", Repeat::kNone},
                                {"diario", Repeat::kDaily},
                                {"dias_uteis", Repeat::kWeekdays},
                                {"semanal", Repeat::kWeekly}};
  for (const Name& name : kNames) {
    if (strcmp(name.text, text) == 0) {
      out = name.repeat;
      return true;
    }
  }
  return false;
}

const char* ReminderBook::repeatLabel(Repeat repeat) {
  switch (repeat) {
    case Repeat::kDaily: return "todo dia";
    case Repeat::kWeekdays: return "dias úteis";
    case Repeat::kWeekly: return "toda semana";
    case Repeat::kNone: break;
  }
  return "";
}

void ReminderBook::whenLabel(const Reminder& r, uint32_t now, uint32_t uptime, char* out, size_t size) {
  const uint32_t left = secondsLeft(r, now, uptime);
  if (r.uptime || (now != 0 && left <= 3600)) {
    if (left < 60) {
      snprintf(out, size, "em %lu s", static_cast<unsigned long>(left));
    } else if (left < 6000) {
      snprintf(out, size, "em %lu min", static_cast<unsigned long>((left + 30) / 60));
    } else {
      snprintf(out, size, "em %lu h %02lu", static_cast<unsigned long>(left / 3600),
               static_cast<unsigned long>(left % 3600 / 60));
    }
    return;
  }
  const struct tm due = localTime(r.due);
  char hour[8];
  strftime(hour, sizeof(hour), "%H:%M", &due);
  if (now != 0) {
    const struct tm today = localTime(now);
    const struct tm tomorrow = localTime(daysLater(now, 1));
    if (due.tm_year == today.tm_year && due.tm_yday == today.tm_yday) {
      snprintf(out, size, "hoje %s", hour);
      return;
    }
    if (due.tm_year == tomorrow.tm_year && due.tm_yday == tomorrow.tm_yday) {
      snprintf(out, size, "amanhã %s", hour);
      return;
    }
  }
  snprintf(out, size, "%02d/%02d %s", due.tm_mday, due.tm_mon + 1, hour);
}

}  // namespace agent
