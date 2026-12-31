#include "services/Settings.h"

#include <Preferences.h>

namespace {
constexpr const char* kNamespace = "tembed-cfg";
}

const Settings::Timezone Settings::kTimezones[] = {
    {"Brasilia (UTC-3)", "<-03>3"},
    {"Fernando de Noronha (UTC-2)", "<-02>2"},
    {"Manaus (UTC-4)", "<-04>4"},
    {"Acre (UTC-5)", "<-05>5"},
    {"UTC", "UTC0"},
    {"Lisboa", "WET0WEST,M3.5.0/1,M10.5.0"},
    {"Nova York", "EST5EDT,M3.2.0,M11.1.0"},
    {"Los Angeles", "PST8PDT,M3.2.0,M11.1.0"},
    {"Buenos Aires (UTC-3)", "<-03>3"},
    {"Toquio (UTC+9)", "JST-9"},
};
const uint8_t Settings::kTimezoneCount = sizeof(kTimezones) / sizeof(kTimezones[0]);

void Settings::begin() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) {
    return;  // first boot: defaults
  }
  data_.brightness = constrain(prefs.getUChar("bright", data_.brightness), 1, 16);
  data_.invertColors = prefs.getBool("invcol", data_.invertColors);
  // "bgr" (up to 1.0.0-rc.7) corrected a wrong default and is ignored: BGR is
  // the default now, and whoever had it on must not get the colours swapped.
  data_.swapRedBlue = prefs.getBool("rgbpanel", data_.swapRedBlue);
  data_.fastDisplay = prefs.getBool("fastlcd", data_.fastDisplay);
  data_.invertEncoder = prefs.getBool("invenc", data_.invertEncoder);
  data_.encoderStep = prefs.getUChar("encstep", data_.encoderStep);
  data_.timezone = prefs.getUChar("tz", data_.timezone);
  if (data_.timezone >= kTimezoneCount) data_.timezone = 0;
  data_.ledBrightness = prefs.getUChar("led", data_.ledBrightness);
  data_.screenTimeoutS = prefs.getUShort("dim", data_.screenTimeoutS);
  data_.screenOffS = prefs.getUShort("off", data_.screenOffS);
  data_.powerSave = prefs.getBool("eco", data_.powerSave);
  data_.gridKeyboard = prefs.getBool("kbgrid", data_.gridKeyboard);
  prefs.getString("name", data_.userName, sizeof(data_.userName));
  prefs.end();
}

SettingsData& Settings::data() {
  return data_;
}

bool Settings::save() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) {
    return false;
  }
  prefs.putUChar("bright", data_.brightness);
  prefs.putBool("invcol", data_.invertColors);
  prefs.putBool("rgbpanel", data_.swapRedBlue);
  prefs.putBool("fastlcd", data_.fastDisplay);
  prefs.putBool("invenc", data_.invertEncoder);
  prefs.putUChar("encstep", data_.encoderStep);
  prefs.putUChar("tz", data_.timezone);
  prefs.putUChar("led", data_.ledBrightness);
  prefs.putUShort("dim", data_.screenTimeoutS);
  prefs.putUShort("off", data_.screenOffS);
  prefs.putBool("eco", data_.powerSave);
  prefs.putBool("kbgrid", data_.gridKeyboard);
  prefs.putString("name", data_.userName);
  prefs.end();
  return true;
}

const char* Settings::timezonePosix() const {
  return kTimezones[data_.timezone].posix;
}

const char* Settings::timezoneLabel() const {
  return kTimezones[data_.timezone].label;
}
