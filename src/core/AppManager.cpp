#include "core/AppManager.h"

#include "hardware/Battery.h"
#include "hardware/Display.h"
#include "hardware/SpiBus.h"
#include "hardware/Storage.h"
#include "services/Settings.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"

namespace {
constexpr uint32_t kIdleFrameMs = 1000;  // status bar clock refresh
constexpr uint8_t kDimLevel = 2;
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
  services_->gfx->snapshot();
  stack_[depth_++] = app;
  app->attach(services_);
  app->onEnter();
  app->invalidate();
  startTransition(true);
}

void AppManager::pop() {
  if (depth_ <= 1) return;
  services_->gfx->snapshot();
  App* leaving = stack_[--depth_];
  stack_[depth_] = nullptr;
  leaving->onExit();
  top()->onResume();
  top()->invalidate();
  startTransition(false);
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
  services_->gfx->snapshot();
  App* leaving = stack_[--depth_];
  stack_[depth_] = nullptr;
  leaving->onExit();
  stack_[depth_++] = app;
  app->attach(services_);
  app->onEnter();
  app->invalidate();
  startTransition(true);
}

void AppManager::home() {
  if (depth_ <= 1) return;
  services_->gfx->snapshot();
  while (depth_ > 1) {
    App* leaving = stack_[--depth_];
    stack_[depth_] = nullptr;
    leaving->onExit();
  }
  top()->onResume();
  top()->invalidate();
  startTransition(false);
}

void AppManager::startTransition(bool forward) {
  transitioning_ = true;
  transitionForward_ = forward;
  transitionStart_ = millis();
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
  Display& display = *services_->display;
  const uint8_t brightness = services_->settings->data().brightness;
  if (display.backlight() != brightness && (top() == nullptr || !top()->ownsBacklight())) {
    // The first input after dimming only wakes the screen.
    display.setBacklight(brightness);
    requestFrame();
    return;
  }
  if (transitioning_ || top() == nullptr) return;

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

  // Dim after inactivity.
  const uint16_t timeout = services_->settings->data().screenTimeoutS;
  if (app->keepAwake() || app->ownsBacklight()) lastInput_ = millis();
  if (timeout > 0 && millis() - lastInput_ > timeout * 1000UL &&
      services_->display->backlight() > kDimLevel) {
    services_->display->setBacklight(kDimLevel);
  }

  const uint32_t now = millis();
  const bool toastVisible = toastDuration_ > 0 && now - toastStart_ < toastDuration_ + 200;
  const bool continuous = transitioning_ || app->animating() || toastVisible;
  if (app->consumeDirty()) frameRequested_ = true;

  const uint32_t interval = continuous ? theme::kFrameMs : kIdleFrameMs;
  if (!frameRequested_ && now - lastFrame_ < interval) return;
  if (frameRequested_ && now - lastFrame_ < theme::kFrameMs) return;  // cap at ~60 fps
  frameRequested_ = false;
  lastFrame_ = now;
  render();
}

void AppManager::render() {
  Gfx& gfx = *services_->gfx;
  App& app = *top();
  TFT_eSprite& c = gfx.canvas();
  c.fillSprite(theme::kBackground);
  app.draw(gfx);
  if (app.showStatusBar()) drawStatusBar(gfx, app);
  drawToast(gfx);

  SpiBus& bus = *services_->spi;
  bus.lock();
  if (transitioning_) {
    const float t = ease::progress(transitionStart_, theme::kTransitionMs);
    const int16_t offset = static_cast<int16_t>(theme::kWidth * ease::outCubic(t));
    gfx.presentSlide(offset, transitionForward_);
    if (t >= 1.0f) transitioning_ = false;
  } else {
    gfx.present();
  }
  bus.unlock();
}

void AppManager::drawStatusBar(Gfx& gfx, App& app) {
  TFT_eSprite& c = gfx.canvas();
  c.fillRect(0, 0, theme::kWidth, theme::kStatusHeight, theme::kBackground);
  gfx.textFit(app.title(), 8, 3, 150, Font::kSmall, theme::kTextMuted);

  int16_t x = theme::kWidth - 8;
  // Battery.
  const Battery::Reading& battery = services_->battery->reading();
  if (battery.valid) {
    const int16_t w = 18, h = 9, y = 5;
    x -= w + 2;
    const uint16_t level = battery.percent <= 15 ? theme::kError
                           : battery.percent <= 30 ? theme::kWarning
                                                   : theme::kText;
    c.drawRoundRect(x, y, w, h, 2, theme::kTextMuted);
    c.fillRect(x + w, y + 3, 2, 3, theme::kTextMuted);
    const int16_t fill = (w - 4) * battery.percent / 100;
    if (fill > 0) c.fillRect(x + 2, y + 2, fill, h - 4, battery.usbPower ? theme::kGood : level);
    char percent[6];
    snprintf(percent, sizeof(percent), "%u%%", battery.percent);
    x -= 4;
    gfx.text(percent, x, 3, Font::kSmall, theme::kTextMuted, TR_DATUM);
    x -= gfx.textWidth(percent, Font::kSmall) + 8;
  }

  // Wi-Fi: four bars, dimmed when offline.
  const WiFiService& wifi = *services_->wifi;
  const bool online = wifi.connected();
  int32_t rssi = online ? wifi.rssi() : -100;
  const uint8_t bars = !online ? 0 : rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1;
  x -= 14;
  for (uint8_t b = 0; b < 4; ++b) {
    const int16_t bh = 3 + b * 2;
    c.fillRect(x + b * 3 + b, 14 - bh, 3, bh, b < bars ? theme::kText : theme::kBorder);
  }
  if (wifi.state() == WiFiService::State::kConnecting ||
      wifi.state() == WiFiService::State::kScanning) {
    c.fillCircle(x - 4, 9, 1 + ((millis() / 300) % 2), theme::kAccent);
  }
  x -= 8;

  // MicroSD.
  if (services_->storage->isMounted()) {
    x -= 8;
    c.fillRoundRect(x, 4, 7, 10, 1, theme::kTextMuted);
    c.fillRect(x + 5, 4, 2, 3, theme::kBackground);
    x -= 6;
  }

  // Clock.
  char clock[8];
  services_->clock->formatTime(clock, sizeof(clock));
  if (services_->clock->valid()) {
    gfx.text(clock, x, 3, Font::kSmall, theme::kText, TR_DATUM);
  }
}

void AppManager::drawToast(Gfx& gfx) {
  if (toastDuration_ == 0) return;
  const uint32_t elapsed = millis() - toastStart_;
  if (elapsed > toastDuration_ + 200u) {
    toastDuration_ = 0;
    return;
  }
  // Slide up for 150 ms, hold, slide down for 200 ms.
  float visible = 1.0f;
  if (elapsed < 150) visible = ease::outCubic(elapsed / 150.0f);
  if (elapsed > toastDuration_) visible = 1.0f - ease::outCubic((elapsed - toastDuration_) / 200.0f);
  const int16_t w = min<int16_t>(300, gfx.textWidth(toast_, Font::kSmall) + 28);
  const int16_t h = 24;
  const int16_t x = (theme::kWidth - w) / 2;
  const int16_t y = theme::kHeight - static_cast<int16_t>((h + 8) * visible);
  gfx.card(x, y, w, h, theme::kSurfaceHigh, theme::kBorder, 12);
  gfx.canvas().fillSmoothCircle(x + 12, y + h / 2, 3, toastColor_);
  gfx.textFit(toast_, x + 20, y + 5, w - 28, Font::kSmall, theme::kText);
}
