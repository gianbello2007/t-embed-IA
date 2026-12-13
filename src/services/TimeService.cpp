#include "services/TimeService.h"

#include "services/WiFiService.h"

namespace {
constexpr time_t kValidAfter = 1700000000;  // 2023-11-14
const char* const kWeekdays[] = {"dom", "seg", "ter", "qua", "qui", "sex", "s\xC3\xA1" "b"};
const char* const kMonths[] = {"jan", "fev", "mar", "abr", "mai", "jun",
                               "jul", "ago", "set", "out", "nov", "dez"};
}  // namespace

void TimeService::begin(const char* posixTimezone) {
  setTimezone(posixTimezone);
}

void TimeService::setTimezone(const char* posixTimezone) {
  strncpy(timezone_, posixTimezone, sizeof(timezone_) - 1);
  setenv("TZ", timezone_, 1);
  tzset();
}

void TimeService::tick(const WiFiService& wifi) {
  if (!requested_ && wifi.connected()) {
    requested_ = true;
    configTzTime(timezone_, "pool.ntp.org", "time.google.com", "a.st1.ntp.br");
    Serial.println("Hora: sincronizando por NTP");
  }
}

bool TimeService::valid() const {
  return time(nullptr) > kValidAfter;
}

void TimeService::formatTime(char* out, size_t size) const {
  if (!valid()) {
    snprintf(out, size, "--:--");
    return;
  }
  const time_t now = time(nullptr);
  struct tm local;
  localtime_r(&now, &local);
  strftime(out, size, "%H:%M", &local);
}

void TimeService::formatDate(char* out, size_t size) const {
  if (!valid()) {
    snprintf(out, size, "sem hora (conecte o Wi-Fi)");
    return;
  }
  const time_t now = time(nullptr);
  struct tm local;
  localtime_r(&now, &local);
  snprintf(out, size, "%s, %d de %s", kWeekdays[local.tm_wday], local.tm_mday,
           kMonths[local.tm_mon]);
}

void TimeService::formatStamp(char* out, size_t size) const {
  if (!valid()) {
    snprintf(out, size, "uptime %lus", millis() / 1000);
    return;
  }
  const time_t now = time(nullptr);
  struct tm local;
  localtime_r(&now, &local);
  strftime(out, size, "%Y-%m-%d %H:%M", &local);
}
