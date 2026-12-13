#include "apps/HomeApp.h"

#include "core/AppManager.h"
#include "hardware/Storage.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"

namespace {
constexpr uint16_t kBootMs = 1400;
constexpr int16_t kTileGap = 74;
constexpr int16_t kTileTop = 82;
}  // namespace

void HomeApp::add(App* app) {
  if (count_ < kMaxApps) apps_[count_++] = app;
}

void HomeApp::onEnter() {
  bootStart_ = millis();
  booting_ = true;
  lastStep_ = millis();
}

bool HomeApp::animating() const {
  return booting_ || fabsf(position_ - selected_) > 0.005f;
}

bool HomeApp::handle(const InputEvent& event) {
  if (booting_) {
    booting_ = false;  // any input skips the intro
    return true;
  }
  switch (event.type) {
    case InputEventType::kRotateClockwise:
      if (selected_ + 1 < count_) ++selected_;
      return true;
    case InputEventType::kRotateCounterClockwise:
      if (selected_ > 0) --selected_;
      return true;
    case InputEventType::kPrimaryClick:
      if (count_ > 0) services_->apps->push(apps_[selected_]);
      return true;
    case InputEventType::kBackClick:
    case InputEventType::kBackLongPress:
      selected_ = 0;  // back on home: jump to the first app
      return true;
    default:
      return false;
  }
}

void HomeApp::drawBoot(Gfx& gfx, float t) {
  TFT_eSprite& c = gfx.canvas();
  c.fillSprite(theme::kBackground);
  const float grow = ease::outCubic(min(1.0f, t * 1.6f));
  const int16_t size = 12 + static_cast<int16_t>(40 * grow);
  const uint16_t mark = c.alphaBlend(static_cast<uint8_t>(255 * grow), theme::kAccent,
                                     theme::kBackground);
  gfx.icon(Icon::kAi, theme::kWidth / 2, 62, size, mark, theme::kBackground);
  const float textIn = constrain((t - 0.35f) / 0.4f, 0.0f, 1.0f);
  const uint16_t ink = c.alphaBlend(static_cast<uint8_t>(255 * textIn), theme::kText,
                                    theme::kBackground);
  gfx.text("T-Embed AI", theme::kWidth / 2, 102 + static_cast<int16_t>(8 * (1 - textIn)),
           Font::kTitle, ink, TC_DATUM);
  const uint16_t sub = c.alphaBlend(static_cast<uint8_t>(200 * textIn), theme::kTextMuted,
                                    theme::kBackground);
  gfx.text("assistente de bolso", theme::kWidth / 2, 128, Font::kSmall, sub, TC_DATUM);
}

void HomeApp::draw(Gfx& gfx) {
  const float bootT = ease::progress(bootStart_, kBootMs);
  if (booting_ && bootT < 1.0f) {
    drawBoot(gfx, bootT);
    return;
  }
  booting_ = false;
  TFT_eSprite& c = gfx.canvas();

  // Clock and date.
  char clock[8];
  char date[40];
  services_->clock->formatTime(clock, sizeof(clock));
  services_->clock->formatDate(date, sizeof(date));
  gfx.text(clock, 14, 18, Font::kClock, theme::kText);

  const int16_t infoX = 170;
  gfx.textFit(date, infoX, 24, theme::kWidth - infoX - 8, Font::kBody, theme::kText);
  const WiFiService& wifi = *services_->wifi;
  char line[48];
  uint16_t dot = theme::kTextFaint;
  if (wifi.connected()) {
    snprintf(line, sizeof(line), "%s", wifi.currentSsid());
    dot = theme::kGood;
  } else if (wifi.state() == WiFiService::State::kConnecting ||
             wifi.state() == WiFiService::State::kScanning) {
    snprintf(line, sizeof(line), "Conectando…");
    dot = theme::kWarning;
  } else {
    snprintf(line, sizeof(line), wifi.configured() ? "Offline" : "Wi-Fi não configurado");
  }
  c.fillSmoothCircle(infoX + 3, 53, 3, dot);
  gfx.textFit(line, infoX + 12, 46, theme::kWidth - infoX - 20, Font::kSmall, theme::kTextMuted);
  const bool sd = services_->storage->isMounted();
  c.fillSmoothCircle(infoX + 3, 69, 3, sd ? theme::kGood : theme::kTextFaint);
  gfx.text(sd ? "MicroSD pronto" : "Sem MicroSD", infoX + 12, 62, Font::kSmall, theme::kTextMuted);

  // Carousel.
  const uint32_t now = millis();
  const float k = min(1.0f, (now - lastStep_) / 1000.0f * 14.0f);
  lastStep_ = now;
  position_ += (selected_ - position_) * k;
  if (fabsf(position_ - selected_) < 0.005f) position_ = selected_;

  for (uint8_t i = 0; i < count_; ++i) {
    const float distance = i - position_;
    if (fabsf(distance) > 2.6f) continue;
    const float focus = max(0.0f, 1.0f - fabsf(distance));
    const int16_t size = 42 + static_cast<int16_t>(16 * focus);
    const int16_t cx = theme::kWidth / 2 + static_cast<int16_t>(distance * kTileGap);
    const int16_t cy = kTileTop + 29;
    const uint16_t fill = c.alphaBlend(static_cast<uint8_t>(255 * focus), theme::kSurfaceHigh,
                                       theme::kSurface);
    gfx.card(cx - size / 2, cy - size / 2, size, size, fill,
             focus > 0.5f ? theme::kAccentDim : theme::kBorder, 14);
    const uint16_t ink = c.alphaBlend(static_cast<uint8_t>(255 * focus), theme::kAccent,
                                      theme::kTextFaint);
    gfx.icon(apps_[i]->icon(), cx, cy, 14 + static_cast<int16_t>(8 * focus), ink, fill);
  }
  if (count_ > 0) {
    gfx.text(apps_[selected_]->name(), theme::kWidth / 2, 143, Font::kTitle, theme::kText,
             TC_DATUM);
  }
  // Page dots.
  const int16_t dotsW = count_ * 8;
  for (uint8_t i = 0; i < count_; ++i) {
    c.fillSmoothCircle(theme::kWidth / 2 - dotsW / 2 + i * 8 + 4, 166, i == selected_ ? 2 : 1,
                       i == selected_ ? theme::kAccent : theme::kTextFaint);
  }
}
