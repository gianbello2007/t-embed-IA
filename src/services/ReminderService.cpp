#include "services/ReminderService.h"

#include <Preferences.h>
#include <time.h>

#include "services/TimeService.h"

namespace {
constexpr const char* kNamespace = "tembed-agenda";
constexpr const char* kKey = "lista";
}  // namespace

void ReminderService::begin(const TimeService& clock) {
  clock_ = &clock;
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return;
  const size_t size = prefs.getBytesLength(kKey);
  if (size > 0 && size < 4000) {
    PString text(size, '\0');
    prefs.getBytes(kKey, &text[0], size);
    book_.load(text.c_str());
  }
  prefs.end();
}

uint32_t ReminderService::now() const {
  return clock_ != nullptr && clock_->valid() ? static_cast<uint32_t>(time(nullptr)) : 0;
}

uint32_t ReminderService::uptime() { return millis() / 1000; }

void ReminderService::changed() {
  ++revision_;
  PString text;
  book_.save(text);
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return;
  if (text.empty()) {
    prefs.remove(kKey);
  } else {
    prefs.putBytes(kKey, text.data(), text.size());
  }
  prefs.end();
}

uint16_t ReminderService::addIn(uint32_t seconds, const char* text) {
  const uint16_t id = book_.addIn(seconds, text, now(), uptime());
  if (id != 0) changed();
  return id;
}

uint16_t ReminderService::addAt(uint32_t due, agent::Repeat repeat, const char* text) {
  const uint16_t id = book_.addAt(due, repeat, text);
  if (id != 0) changed();
  return id;
}

bool ReminderService::remove(uint16_t id) {
  if (!book_.remove(id)) return false;
  changed();
  return true;
}

const agent::Reminder* ReminderService::find(uint16_t id) const {
  for (const agent::Reminder& reminder : book_.all()) {
    if (reminder.id == id) return &reminder;
  }
  return nullptr;
}

void ReminderService::whenLabel(const agent::Reminder& reminder, char* out, size_t size) const {
  agent::ReminderBook::whenLabel(reminder, now(), uptime(), out, size);
}

void ReminderService::tick() {
  if (millis() - lastTick_ < 250) return;
  lastTick_ = millis();
  const uint32_t clock = now();
  if (!synced_ && clock != 0) {
    synced_ = true;
    if (book_.synced(clock, uptime())) changed();
  }
  if (ringing_ || !book_.takeDue(clock, uptime(), current_)) return;
  ringing_ = true;
  changed();
}
