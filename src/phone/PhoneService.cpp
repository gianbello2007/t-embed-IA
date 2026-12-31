#include "phone/PhoneService.h"

#include <Preferences.h>
#include <esp_heap_caps.h>
#include <sys/time.h>

#include "ai/AiService.h"
#include "apps/EditorApp.h"
#include "apps/FilesApp.h"
#include "core/AppManager.h"
#include "core/HealthMonitor.h"
#include "core/PowerManager.h"
#include "core/Services.h"
#include "hardware/Battery.h"
#include "hardware/Input.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"
#include "ui/Gfx.h"

namespace phone {
namespace {

constexpr const char* kPrefs = "tembed-phone";
constexpr uint32_t kTaskStack = 8192;
constexpr uint32_t kPublishMs = 200;
constexpr uint32_t kMovingMs = 3000;  // a stalled transfer leaves the screen

template <size_t N>
void copy(char (&out)[N], const char* text) {
  strncpy(out, text, N - 1);
  out[N - 1] = '\0';
}

bool savedOn() {
  Preferences prefs;
  if (!prefs.begin(kPrefs, true)) return false;
  const bool on = prefs.getBool("on", false);
  prefs.end();
  return on;
}

void saveOn(bool on) {
  Preferences prefs;
  if (!prefs.begin(kPrefs, false)) return;
  prefs.putBool("on", on);
  prefs.end();
}

}  // namespace

// ------------------------------------------------------------------ main loop

void PhoneService::begin(Services& services, bool mayStart) {
  services_ = &services;
  if (!mayStart || !savedOn()) return;
  const char* why = "";
  if (!turnOn(why)) services_->health->log("Bluetooth: %s", why);
}

bool PhoneService::turnOn(const char*& why) {
  if (ble_.running()) return true;
  if (task_ == nullptr) {
    stopping_ = false;
    stopped_ = false;
    if (xTaskCreatePinnedToCore(taskMain, "celular", kTaskStack, this, 2, &task_, 0) != pdPASS) {
      task_ = nullptr;
      stopped_ = true;
      why = "Sem memória para o Bluetooth";
      return false;
    }
  }
  // With both radios on, the Wi-Fi driver insists on its power saving (it
  // aborts otherwise), so this comes first.
  services_->wifi->setBluetooth(true);
  const uint32_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (!ble_.start(task_, why)) {
    turnOff();
    return false;
  }
  services_->health->log("Bluetooth ligado: memória interna %u -> %u KB, maior bloco %u KB",
                         static_cast<unsigned>(before / 1024),
                         static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                         static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
  saveOn(true);
  return true;
}

void PhoneService::turnOff() {
  if (task_ != nullptr) {
    ble_.close();  // whoever is waiting for room gives up
    stopping_ = true;
    xTaskNotifyGive(task_);
    for (int i = 0; i < 1000 && !stopped_; ++i) vTaskDelay(pdMS_TO_TICKS(10));
    task_ = nullptr;
  }
  const bool wasOn = ble_.running();
  ble_.stop();
  services_->wifi->setBluetooth(false);
  if (wasOn) saveOn(false);
}

void PhoneService::forgetPhones() { ble_.forgetPhones(); }

PhoneService::State PhoneService::state() const {
  if (!ble_.running()) return State::kOff;
  if (connected_) return State::kConnected;
  return ble_.code() != 0 ? State::kPairing : State::kWaiting;
}

void PhoneService::phoneName(char* out, size_t size) const {
  portENTER_CRITICAL(&mux_);
  strncpy(out, phoneName_, size - 1);
  portEXIT_CRITICAL(&mux_);
  out[size - 1] = '\0';
}

bool PhoneService::moving(Moving& out) const {
  portENTER_CRITICAL(&mux_);
  out = moving_;
  const uint32_t at = movingAt_;
  const uint32_t since = movingSince_;
  const uint32_t from = movingFrom_;
  portEXIT_CRITICAL(&mux_);
  if (out.size == 0 || millis() - at > kMovingMs) return false;
  const uint32_t elapsed = at - since;
  out.bytesPerSecond = elapsed < 300 ? 0 : static_cast<uint32_t>(1000ULL * (out.done - from) / elapsed);
  return true;
}

void PhoneService::publish() {
  Status s;
  AppManager& apps = *services_->apps;
  const Battery::Reading& battery = services_->battery->reading();
  if (battery.valid) {
    s.battery = battery.percent;
    s.millivolts = battery.millivolts;
    s.milliamps = battery.milliamps;
    s.decidegrees = static_cast<int16_t>(battery.temperatureC * 10);
    s.minutesLeft = battery.usbPower ? battery.minutesToFull : battery.minutesToEmpty;
    if (battery.usbPower) s.flags |= Status::kCharging;
  }
  if (services_->files->available()) s.flags |= Status::kCard;
  if (services_->ai->busy()) s.flags |= Status::kThinking;
  const WiFiService& wifi = *services_->wifi;
  if (wifi.connected()) {
    s.flags |= Status::kWifiOn;
    s.rssi = static_cast<int8_t>(max<int32_t>(-127, wifi.rssi()));
    copy(s.network, wifi.currentSsid());
    copy(s.ip, wifi.ipAddress().c_str());
  }
  App* top = apps.top();
  if (top != nullptr) {
    copy(s.screen, top->title());
    if (top->takesText()) s.flags |= Status::kKeyboard;
  }
  s.uptime = millis() / 1000;
  s.freeMemory = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  const char* editing = apps.contains(services_->editorApp) ? services_->editorApp->openPath() : "";

  portENTER_CRITICAL(&mux_);
  status_ = s;
  copy(editing_, editing);
  portEXIT_CRITICAL(&mux_);
}

void PhoneService::tick() {
  if (!ble_.running()) return;
  AppManager& apps = *services_->apps;
  const uint32_t now = millis();
  if (now - publishedAt_ >= kPublishMs) {
    publishedAt_ = now;
    publish();
  }

  // Text written on the phone goes to the open keyboard.
  if (textUsed_ > 0 || textDone_) {
    char text[kTextRoom + 1];
    portENTER_CRITICAL(&mux_);
    const size_t length = textUsed_;
    const bool done = textDone_;
    memcpy(text, text_, length);
    textUsed_ = 0;
    textDone_ = false;
    portEXIT_CRITICAL(&mux_);
    text[length] = '\0';
    if (services_->power->wake()) apps.requestFrame();
    App* top = apps.top();
    if (top != nullptr) top->insertText(text, done);
    publish();
  }

  if (watched_) {
    if (frameFirst_.exchange(false)) {
      services_->power->wake();
      apps.requestFrame();
      frameSeen_ = services_->gfx->changes() - 1;
    }
    const uint32_t changes = services_->gfx->changes();
    if (frameWanted_ && changes != frameSeen_) {
      frameSeen_ = changes;
      memcpy(frame_, services_->gfx->canvas().pixels(), static_cast<size_t>(theme::kWidth) * theme::kHeight * 2);
      frameWanted_ = false;
      frameReady_ = true;
      if (task_ != nullptr) xTaskNotifyGive(task_);
    }
  }

  if (filesChanged_.exchange(false) && apps.top() == services_->filesApp) services_->filesApp->refresh();

  const char* refusal = ble_.takeRefusal();
  if (refusal[0] != '\0') apps.toast(refusal, theme::kWarning, 3500);
  if (connected_ != wasConnected_) {
    wasConnected_ = connected_;
    apps.toast(wasConnected_ ? "Celular conectado" : "Celular desconectado",
               wasConnected_ ? theme::kGood : theme::kText);
  }
}

// ----------------------------------------------------------------- phone task

void PhoneService::taskMain(void* self) {
  PhoneService& service = *static_cast<PhoneService*>(self);
  uint32_t rested = millis();
  while (!service.stopping_) {
    if (service.serve()) {
      // The idle task of this core must run now and then (watchdog).
      if (millis() - rested >= 40) {
        vTaskDelay(1);
        rested = millis();
      }
      continue;
    }
    const uint32_t wait = service.wifiSession_ || service.wifi_.waiting() ? 3 : service.watched_ ? 8 : 60;
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait));
    rested = millis();
  }
  service.endSessions();
  service.stopped_ = true;
  vTaskDelete(nullptr);
}

void PhoneService::endSessions() {
  wifiSession_.reset();
  wifi_.close();
  bleSession_.reset();
  bleConnection_ = 0;
  if (upload_.token != 0) dropUpload(upload_, *services_->files);
  connected_ = false;
  fast_ = false;
}

bool PhoneService::serve() {
  bool busy = false;
  const uint32_t connection = ble_.connection();
  if (connection != bleConnection_) {
    bleSession_.reset();
    connected_ = false;
    // The key of the fast lane came through the connection that ended.
    if (connection == 0 && !wifiSession_) wifi_.close();
    bleConnection_ = connection;
    if (connection != 0) {
      ble_.serve(connection);
      bleSession_.reset(new Session(ble_, *this, *services_->files, upload_));
      if (!bleSession_->begin()) bleSession_.reset();
    }
    busy = true;
  }
  if (bleSession_) {
    busy = bleSession_->work() || busy;
    if (!bleSession_->alive()) {
      bleSession_.reset();
      connected_ = false;
      ble_.close();
    }
  }

  if (wifi_.poll()) {
    wifiSession_.reset(new Session(wifi_, *this, *services_->files, upload_));
    if (!wifiSession_->begin()) wifiSession_.reset();
    busy = true;
  }
  if (wifiSession_) {
    servingWifi_ = true;
    busy = wifiSession_->work() || busy;
    servingWifi_ = false;
    if (!wifiSession_->alive() || millis() - wifiSession_->lastHeard() > kWifiSilenceMs) {
      wifiSession_.reset();
      wifi_.close();
    }
  }
  fast_ = wifiSession_ != nullptr;

  if (upload_.token != 0 && upload_.owner == nullptr && millis() - upload_.touched > Upload::kKeepMs) {
    dropUpload(upload_, *services_->files);
  }
  return busy;
}

void PhoneService::greeted(const char* name) {
  portENTER_CRITICAL(&mux_);
  copy(phoneName_, name[0] != '\0' ? name : "Celular");
  portEXIT_CRITICAL(&mux_);
  connected_ = true;
}

void PhoneService::status(Status& out) {
  portENTER_CRITICAL(&mux_);
  out = status_;
  portEXIT_CRITICAL(&mux_);
}

void PhoneService::press(InputEventType type) { services_->input->press(type); }

bool PhoneService::type(const char* text, size_t length, bool done) {
  if (length > kTextRoom) return false;
  for (int i = 0; i < 100; ++i) {
    portENTER_CRITICAL(&mux_);
    const bool keyboard = (status_.flags & Status::kKeyboard) != 0;
    const bool fits = !textDone_ && textUsed_ + length <= kTextRoom;
    if (keyboard && fits) {
      memcpy(text_ + textUsed_, text, length);
      textUsed_ += length;
      textDone_ = done;
    }
    portEXIT_CRITICAL(&mux_);
    if (!keyboard) return false;
    if (fits) return true;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  return false;
}

void PhoneService::setClock(uint32_t unixTime) {
  // The phone's clock serves until the network's arrives.
  if (services_->clock->valid() || unixTime < 1700000000u) return;
  timeval now;
  now.tv_sec = static_cast<time_t>(unixTime);
  now.tv_usec = 0;
  settimeofday(&now, nullptr);
}

bool PhoneService::offerWifi(WifiOffer& offer, const char*& why) {
  Status now;
  status(now);
  unsigned a, b, c, d;
  if ((now.flags & Status::kWifiOn) == 0 || sscanf(now.ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) {
    why = "O T-Embed está sem Wi-Fi.";
    return false;
  }
  if (servingWifi_) {
    why = "O Wi-Fi rápido já está em uso.";
    return false;
  }
  wifiSession_.reset();
  const uint8_t ip[4] = {static_cast<uint8_t>(a), static_cast<uint8_t>(b), static_cast<uint8_t>(c),
                         static_cast<uint8_t>(d)};
  return wifi_.offer(ip, offer, why);
}

bool PhoneService::watch(bool on) {
  if (!on) {
    if (watchers_ > 0) --watchers_;
    watched_ = watchers_ > 0;
    return true;
  }
  if (frame_ == nullptr) {
    frame_ = static_cast<uint16_t*>(psramAlloc(static_cast<size_t>(theme::kWidth) * theme::kHeight * 2));
    if (frame_ == nullptr) return false;
  }
  ++watchers_;
  frameReady_ = false;
  frameFirst_ = true;
  frameWanted_ = true;
  watched_ = true;
  return true;
}

const uint16_t* PhoneService::takeFrame() { return frameReady_ ? frame_ : nullptr; }

void PhoneService::frameDone() {
  frameReady_ = false;
  frameWanted_ = true;
}

const char* PhoneService::inUse(const char* path) {
  char editing[kMaxPath + 1];
  portENTER_CRITICAL(&mux_);
  memcpy(editing, editing_, sizeof(editing));
  portEXIT_CRITICAL(&mux_);
  if (editing[0] != '\0' && paths::within(editing, path)) return "Está aberto no editor do T-Embed.";
  return nullptr;
}

void PhoneService::moving(const char* name, bool toPhone, uint32_t done, uint32_t size) {
  const uint32_t now = millis();
  portENTER_CRITICAL(&mux_);
  if (size != moving_.size || toPhone != moving_.toPhone || done < moving_.done || strncmp(name, moving_.name, sizeof(moving_.name) - 1) != 0) {
    copy(moving_.name, name);
    moving_.toPhone = toPhone;
    moving_.size = size;
    movingFrom_ = done;
    movingSince_ = now;
  }
  moving_.done = done;
  movingAt_ = now;
  portEXIT_CRITICAL(&mux_);
}

}  // namespace phone
