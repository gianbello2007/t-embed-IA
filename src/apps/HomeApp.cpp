#include "apps/HomeApp.h"

#include <time.h>

#include "ai/AiConfig.h"
#include "core/AppManager.h"
#include "hardware/Battery.h"
#include "hardware/Storage.h"
#include "services/Settings.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"

namespace {
constexpr uint16_t kBootMs = 1700;
constexpr uint16_t kBootWalkMs = 750;

// Greeting.
constexpr int16_t kMascotX = 58;
constexpr int16_t kMascotGround = 84;
constexpr int16_t kGreetingX = 112;

// Dock.
constexpr int16_t kDockTop = 98;
constexpr int16_t kTile = 44;
constexpr int16_t kTileGap = 8;
constexpr int16_t kDockLeft = 12;
constexpr int16_t kSummaryTop = 149;
}  // namespace

void HomeApp::add(App* app) {
  if (count_ < kMaxApps) apps_[count_++] = app;
}

void HomeApp::onEnter() {
  bootStart_ = millis();
  booting_ = true;
  lastStep_ = millis();
}

void HomeApp::onResume() {
  lastStep_ = millis();
  mascot_.play(Mascot::Mood::kIdle);
}

const char* HomeApp::title() const {
  if (!services_->clock->valid()) return "T-Embed AI";
  services_->clock->formatDate(title_, sizeof(title_));
  return title_;
}

bool HomeApp::animating() const {
  return booting_ || fabsf(position_ - selected_) > 0.002f || nudge_ != 0.0f || mascot_.animating();
}

bool HomeApp::handle(const InputEvent& event) {
  if (booting_) {
    booting_ = false;  // any input skips the intro
    return true;
  }
  switch (event.type) {
    case InputEventType::kRotateClockwise:
      if (selected_ + 1 < count_) {
        ++selected_;
      } else {
        nudge_ = -8.0f;
      }
      return true;
    case InputEventType::kRotateCounterClockwise:
      if (selected_ > 0) {
        --selected_;
      } else {
        nudge_ = 8.0f;
      }
      return true;
    case InputEventType::kPrimaryClick:
      if (count_ > 0) services_->apps->push(apps_[selected_]);
      return true;
    case InputEventType::kBackClick:
    case InputEventType::kBackLongPress:
      if (selected_ == 0) mascot_.play(Mascot::Mood::kHappy);
      selected_ = 0;  // back on home: jump to the first app
      return true;
    default:
      return false;
  }
}

void HomeApp::drawBoot(Gfx& gfx, uint32_t elapsed) {
  const int16_t cx = theme::kWidth / 2;
  const float walk = min(1.0f, elapsed / static_cast<float>(kBootWalkMs));
  if (walk < 1.0f) {
    mascot_.setMood(Mascot::Mood::kWalking);
  } else {
    mascot_.setMood(Mascot::Mood::kHappy);
  }
  const int16_t x = static_cast<int16_t>(-50 + (cx + 50) * ease::outCubic(walk));
  mascot_.draw(gfx, x, 92, 5);
  const float in = constrain((static_cast<float>(elapsed) - kBootWalkMs) / 350.0f, 0.0f, 1.0f);
  if (in <= 0.0f) return;
  const uint8_t alpha = static_cast<uint8_t>(255 * in);
  const int16_t rise = static_cast<int16_t>(8 * (1.0f - ease::outCubic(in)));
  gfx.text("T-Embed AI", cx, 100 + rise, Font::kDisplay,
           Canvas::alphaBlend(alpha, theme::kText, theme::kBackground), TC_DATUM);
  gfx.text("seu assistente de bolso", cx, 138 + rise, Font::kSmall,
           Canvas::alphaBlend(alpha, theme::kTextMuted, theme::kBackground), TC_DATUM);
}

const char* HomeApp::statusLine(uint16_t& dot) const {
  const WiFiService& wifi = *services_->wifi;
  const Battery::Reading& battery = services_->battery->reading();
  dot = theme::kWarning;
  if (battery.valid && battery.percent <= 10 && !battery.usbPower) return "Bateria no fim: conecte o cabo";
  if (!wifi.connected()) {
    if (wifi.state() == WiFiService::State::kConnecting || wifi.state() == WiFiService::State::kScanning) {
      return "Conectando ao Wi-Fi…";
    }
    return wifi.configured() ? "Sem conexão com o Wi-Fi" : "Configure o Wi-Fi em Configurações";
  }
  if (!services_->aiConfig->hasKey(services_->aiConfig->prefs().provider)) return "Falta a chave da IA (Configurações)";
  if (!services_->storage->isMounted()) return "Sem MicroSD: nada fica salvo";
  dot = theme::kGood;
  return "Como posso ajudar?";
}

void HomeApp::drawGreeting(Gfx& gfx) {
  mascot_.draw(gfx, kMascotX, kMascotGround, 4);

  const char* hello = "Olá";
  if (services_->clock->valid()) {
    const time_t now = time(nullptr);
    struct tm local;
    localtime_r(&now, &local);
    hello = local.tm_hour < 5 ? "Boa madrugada" : local.tm_hour < 12 ? "Bom dia" : local.tm_hour < 18 ? "Boa tarde"
                                                                                                       : "Boa noite";
  }
  const char* name = services_->settings->data().userName;
  char greeting[64];
  snprintf(greeting, sizeof(greeting), "%s%s%s", hello, name[0] != '\0' ? ", " : "", name);
  const int16_t room = theme::kWidth - kGreetingX - 10;
  if (gfx.textWidth(greeting, Font::kDisplay) <= room) {
    gfx.text(greeting, kGreetingX, 30, Font::kDisplay, theme::kText);
  } else {
    gfx.textFit(greeting, kGreetingX, 37, room, Font::kTitle, theme::kText);
  }
  uint16_t dot = theme::kGood;
  const char* line = statusLine(dot);
  gfx.canvas().fillSmoothCircle(kGreetingX + 4, 76, 3, dot);
  gfx.textFit(line, kGreetingX + 14, 68, room - 14, Font::kSmall, theme::kTextMuted);
}

void HomeApp::drawDock(Gfx& gfx) {
  if (count_ == 0) return;
  Canvas& c = gfx.canvas();
  const uint32_t now = millis();
  const float dt = min(0.1f, (now - lastStep_) / 1000.0f);
  lastStep_ = now;
  position_ += (selected_ - position_) * (1.0f - expf(-dt * 16.0f));
  if (fabsf(position_ - selected_) < 0.002f) position_ = selected_;
  nudge_ *= expf(-dt * 14.0f);
  if (fabsf(nudge_) < 0.4f) nudge_ = 0.0f;

  // The selected tile opens into a pill with the app's name; its neighbours
  // open and close as the position moves between them.
  float left[kMaxApps];
  float width[kMaxApps];
  float focus[kMaxApps];
  float x = 0;
  float centre = 0;
  for (uint8_t i = 0; i < count_; ++i) {
    focus[i] = max(0.0f, 1.0f - fabsf(i - position_));
    width[i] = kTile + focus[i] * (gfx.textWidth(apps_[i]->name(), Font::kBold) + 10);
    left[i] = x;
    x += width[i] + kTileGap;
    centre += focus[i] * (left[i] + width[i] / 2);
  }
  const float total = x - kTileGap;
  const float view = theme::kWidth - 2 * kDockLeft;
  const float scroll = constrain(centre - view / 2, 0.0f, max(0.0f, total - view));

  float selectedCentre = 0;
  for (uint8_t i = 0; i < count_; ++i) {
    const int16_t tx = static_cast<int16_t>(lroundf(kDockLeft + left[i] - scroll + nudge_));
    const int16_t tw = static_cast<int16_t>(lroundf(width[i]));
    if (i == selected_) selectedCentre = tx + tw / 2.0f;
    if (tx >= theme::kWidth || tx + tw <= 0) continue;
    const uint8_t f = static_cast<uint8_t>(255 * focus[i]);
    c.fillSmoothRoundRect(tx, kDockTop, tw, kTile, 13, Canvas::alphaBlend(f, theme::kAccent, theme::kSurface));
    gfx.icon(apps_[i]->icon(), tx + kTile / 2, kDockTop + kTile / 2, 20,
             Canvas::alphaBlend(f, theme::kAccentInk, theme::kTextMuted));
    if (focus[i] > 0.15f) {
      c.setViewport(tx, kDockTop, tw - 6, kTile);
      const uint16_t under = Canvas::alphaBlend(f, theme::kAccent, theme::kSurface);
      gfx.text(apps_[i]->name(), tx + kTile - 5, kDockTop + 11, Font::kBold,
               Canvas::alphaBlend(f, theme::kAccentInk, under));
      c.resetViewport();
    }
  }
  gfx.textFit(apps_[selected_]->summary(), theme::kWidth / 2, kSummaryTop, theme::kWidth - 24, Font::kSmall,
              theme::kTextMuted, TC_DATUM);

  // The mascot watches the selected app.
  mascot_.lookAt((selectedCentre - kMascotX) / 130.0f);
}

void HomeApp::draw(Gfx& gfx) {
  if (booting_) {
    const uint32_t elapsed = millis() - bootStart_;
    if (elapsed < kBootMs) {
      drawBoot(gfx, elapsed);
      return;
    }
    booting_ = false;
  }
  if (mascot_.mood() == Mascot::Mood::kWalking || (mascot_.mood() == Mascot::Mood::kHappy && !mascot_.animating())) {
    mascot_.play(Mascot::Mood::kIdle);
  }
  drawDock(gfx);  // first: it tells the mascot where to look
  drawGreeting(gfx);
}
