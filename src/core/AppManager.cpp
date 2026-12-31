#include "core/AppManager.h"

#include "ai/AiService.h"
#include "core/HealthMonitor.h"
#include "core/PowerManager.h"
#include "hardware/Battery.h"
#include "hardware/Display.h"
#include "hardware/SpiBus.h"
#include "hardware/Storage.h"
#include "phone/PhoneService.h"
#include "services/Settings.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"

namespace {
constexpr uint32_t kIdleFrameMs = 1000;  // status bar clock refresh
constexpr uint32_t kSparkFrameMs = 50;   // spark in the status bar
}  // namespace

void AppManager::begin(Services& services, App* root) {
  services_ = &services;
  depth_ = 0;
  stack_[depth_++] = root;
  root->attach(services_);
  root->onEnter();
  lastInput_ = millis();
  requestFrame();
}

App* AppManager::top() const {
  return depth_ > 0 ? stack_[depth_ - 1] : nullptr;
}

uint8_t AppManager::depth() const {
  return depth_;
}

void AppManager::push(App* app) {
  if (app == nullptr || depth_ >= kMaxDepth) return;
  const bool bar = top() == nullptr || top()->showStatusBar();
  stack_[depth_++] = app;
  app->attach(services_);
  app->onEnter();
  app->invalidate();
  startTransition(true, bar);
}

void AppManager::pop() {
  if (depth_ <= 1) return;
  const bool bar = top()->showStatusBar();
  App* leaving = stack_[--depth_];
  stack_[depth_] = nullptr;
  leaving->onExit();
  top()->onResume();
  top()->invalidate();
  startTransition(false, bar);
}

bool AppManager::contains(const App* app) const {
  for (uint8_t i = 0; i < depth_; ++i) {
    if (stack_[i] == app) return true;
  }
  return false;
}

void AppManager::replace(App* app) {
  if (app == nullptr) return;
  if (depth_ <= 1) {
    push(app);
    return;
  }
  const bool bar = top()->showStatusBar();
  App* leaving = stack_[--depth_];
  stack_[depth_] = nullptr;
  leaving->onExit();
  stack_[depth_++] = app;
  app->attach(services_);
  app->onEnter();
  app->invalidate();
  startTransition(true, bar);
}

void AppManager::home() {
  if (depth_ <= 1) return;
  const bool bar = top()->showStatusBar();
  while (depth_ > 1) {
    App* leaving = stack_[--depth_];
    stack_[depth_] = nullptr;
    leaving->onExit();
  }
  top()->onResume();
  top()->invalidate();
  startTransition(false, bar);
}

void AppManager::startTransition(bool forward, bool barBefore) {
  requestFrame();
  // Without a mirror of the panel (or before the first frame) screens change
  // at once.
  if (!services_->gfx->canSlide()) return;
  transitioning_ = true;
  transitionDrawn_ = false;
  transitionForward_ = forward;
  // The status bar stays still when both screens have one.
  transitionTop_ = barBefore && top()->showStatusBar() ? theme::kStatusHeight : 0;
  transitionStart_ = millis();
}

void AppManager::endTransition() {
  if (!transitioning_) return;
  transitioning_ = false;
  services_->gfx->invalidatePanel();  // it holds a frame of the slide
  requestFrame();
}

void AppManager::requestFrame() {
  frameRequested_ = true;
}

uint32_t AppManager::lastInputAt() const {
  return lastInput_;
}

void AppManager::toast(const char* text, uint16_t color, uint16_t durationMs) {
  strncpy(toast_, text, sizeof(toast_) - 1);
  toast_[sizeof(toast_) - 1] = '\0';
  toastColor_ = color == 0xFFFF ? theme::kText : color;
  toastStart_ = millis();
  toastDuration_ = durationMs;
  requestFrame();
}

void AppManager::handle(const InputEvent& event) {
  lastInput_ = millis();
  if (services_->power != nullptr && services_->power->wake()) {
    // The first input after dimming or turning the screen off only wakes it.
    requestFrame();
    return;
  }
  if (top() == nullptr) return;
  // An input during a transition ends it: the interface never makes the user
  // wait for an animation.
  endTransition();

  App* app = top();
  if (app->handle(event)) {
    requestFrame();
    return;
  }
  if (event.type == InputEventType::kBackClick) {
    pop();
  } else if (event.type == InputEventType::kBackLongPress) {
    home();
  }
  requestFrame();
}

void AppManager::tick() {
  App* app = top();
  if (app == nullptr) return;
  app->tick();

  // Dim and turn off after inactivity (PowerManager).
  const bool hold = app->keepAwake() || app->ownsBacklight() || (services_->phone != nullptr && services_->phone->watched());
  if (hold) lastInput_ = millis();
  if (services_->power != nullptr) {
    services_->power->update(millis() - lastInput_, hold);
    if (services_->power->screenOff()) return;  // nothing is drawn while the panel sleeps
  }

  const uint32_t now = millis();
  const bool toastVisible = toastDuration_ > 0 && now - toastStart_ < toastDuration_ + 200;
  const bool continuous = transitioning_ || app->animating() || toastVisible;
  if (app->consumeDirty()) frameRequested_ = true;

  const uint32_t interval = continuous ? theme::kFrameMs : aiInBackground(*app) ? kSparkFrameMs : kIdleFrameMs;
  if (!frameRequested_ && now - lastFrame_ < interval) return;
  if (frameRequested_ && now - lastFrame_ < theme::kFrameMs) return;  // cap at ~60 fps
  frameRequested_ = false;
  lastFrame_ = now;
  render();
}

bool AppManager::aiInBackground(App& app) const {
  return app.showStatusBar() && services_->ai != nullptr && services_->ai->busy();
}

void AppManager::render() {
  const uint32_t started = micros();
  Gfx& gfx = *services_->gfx;
  App& app = *top();
  // The new screen is drawn once per transition; the slide only moves pixels.
  if (!transitioning_ || !transitionDrawn_) {
    gfx.canvas().fillSprite(theme::kBackground);
    app.draw(gfx);
    if (app.showStatusBar()) drawStatusBar(gfx, app);
    drawToast(gfx);
    transitionDrawn_ = true;
  }

  SpiBus& bus = *services_->spi;
  bus.lock();
  if (transitioning_) {
    const float t = ease::progress(transitionStart_, theme::kTransitionMs);
    if (t < 1.0f) {
      gfx.presentSlide(static_cast<int16_t>(theme::kWidth * ease::outCubic(t)), transitionForward_, transitionTop_);
    } else {
      endTransition();
      gfx.present();
    }
  } else {
    gfx.present();
  }
  bus.unlock();
  if (services_->health != nullptr) services_->health->noteFrame(micros() - started);
}

void AppManager::drawStatusBar(Gfx& gfx, App& app) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, 0, theme::kWidth, theme::kStatusHeight, theme::kBackground);

  int16_t x = theme::kWidth - 12;
  // Battery: level inside the outline, percentage beside it.
  const Battery::Reading& battery = services_->battery->reading();
  if (battery.valid) {
    const int16_t w = 21, h = 11, y = 6;
    x -= w + 2;
    const uint16_t level = battery.usbPower          ? theme::kGood
                           : battery.percent <= 15 ? theme::kError
                           : battery.percent <= 30 ? theme::kWarning
                                                   : theme::kText;
    c.drawRoundRect(x, y, w, h, 3, theme::kTextFaint);
    c.fillRect(x + w + 1, y + 4, 1, 3, theme::kTextFaint);
    const int16_t fill = max<int16_t>(2, (w - 4) * battery.percent / 100);
    c.fillSmoothRoundRect(x + 2, y + 2, fill, h - 4, 1.5f, level);
    char percent[6];
    snprintf(percent, sizeof(percent), "%u%%", battery.percent);
    x -= 5;
    gfx.text(percent, x, 4, Font::kSmall, theme::kTextMuted, TR_DATUM);
    x -= gfx.textWidth(percent, Font::kSmall) + 9;
  }

  // Wi-Fi: four bars; a crossed icon when offline, a spark while connecting.
  const WiFiService& wifi = *services_->wifi;
  if (wifi.connected()) {
    const int32_t rssi = wifi.rssi();
    const uint8_t bars = rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1;
    x -= 15;
    for (uint8_t b = 0; b < 4; ++b) {
      const int16_t bh = 3 + b * 3 - (b > 1 ? 1 : 0);
      c.fillRect(x + b * 4, 17 - bh, 3, bh, b < bars ? theme::kText : theme::kBorder);
    }
  } else if (wifi.state() == WiFiService::State::kConnecting || wifi.state() == WiFiService::State::kScanning) {
    x -= 14;
    gfx.spark(x + 7, 11, 6, theme::kAccent);
  } else {
    x -= 14;
    gfx.icon(Icon::kWifiOff, x + 7, 11, 14, theme::kTextFaint);
  }
  x -= 9;

  if (services_->clock->valid()) {
    char clock[8];
    services_->clock->formatTime(clock, sizeof(clock));
    gfx.text(clock, x, 4, Font::kSmall, theme::kText, TR_DATUM);
    x -= gfx.textWidth(clock, Font::kSmall) + 9;
  }

  if (services_->phone != nullptr && services_->phone->state() == phone::PhoneService::State::kConnected) {
    x -= 14;
    gfx.icon(Icon::kPhone, x + 7, 11, 14, theme::kText);
    x -= 6;
  }

  // An answer on its way while another screen is open.
  if (aiInBackground(app)) {
    gfx.spark(x - 6, 11, 6, theme::kAccent);
    x -= 20;
  }
  gfx.textFit(app.title(), theme::kPadding, 1, x - theme::kPadding - 6, Font::kHeading, theme::kText);
}

void AppManager::drawToast(Gfx& gfx) {
  if (toastDuration_ == 0) return;
  const uint32_t elapsed = millis() - toastStart_;
  if (elapsed > toastDuration_ + 200u) {
    toastDuration_ = 0;
    return;
  }
  // Slides up, holds, slides down.
  float visible = 1.0f;
  if (elapsed < 180) visible = ease::outCubic(elapsed / 180.0f);
  if (elapsed > toastDuration_) visible = 1.0f - ease::outCubic((elapsed - toastDuration_) / 200.0f);
  const bool plain = toastColor_ == theme::kText;
  const int16_t inset = plain ? 14 : 32;
  const int16_t w = min<int16_t>(theme::kWidth - 16, gfx.textWidth(toast_, Font::kSmall) + inset + 14);
  const int16_t h = 27;
  const int16_t x = (theme::kWidth - w) / 2;
  const int16_t y = theme::kHeight - static_cast<int16_t>((h + 8) * visible);
  gfx.card(x, y, w, h, theme::kText, theme::kText, 13);
  if (!plain) {
    const Icon icon = toastColor_ == theme::kGood      ? Icon::kCheck
                      : toastColor_ == theme::kError   ? Icon::kCross
                      : toastColor_ == theme::kWarning ? Icon::kAlert
                                                       : Icon::kAi;
    gfx.icon(icon, x + 18, y + h / 2, 14, Canvas::alphaBlend(150, toastColor_, theme::kBackground));
  }
  gfx.textFit(toast_, x + inset, y + 6, w - inset - 12, Font::kSmall, theme::kBackground);
}
