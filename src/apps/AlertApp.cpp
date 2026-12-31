#include "apps/AlertApp.h"

#include <time.h>

#include "agent/Signals.h"
#include "ai/AiConfig.h"
#include "core/AppManager.h"
#include "hardware/Microphone.h"
#include "services/ReminderService.h"

namespace {
constexpr uint32_t kSoundEveryMs = 3500;
constexpr uint32_t kSnoozeS = 5 * 60;
constexpr uint8_t kLeastVolume = 40;  // an alarm nobody hears is no alarm
constexpr uint32_t kIgnoreInputMs = 700;  // a press meant for the screen that was open
}  // namespace

void AlertApp::service() {
  if (!services_->reminders->ringing() || services_->apps->contains(this)) return;
  if (services_->mic->recording()) return;  // at most 30 s
  if (services_->apps->depth() < AppManager::kMaxDepth) {
    services_->apps->push(this);
    return;
  }
  // No room for one more screen.
  const PString& text = services_->reminders->current().text;
  services_->apps->toast(text.empty() ? "Acabou o tempo" : text.c_str(), theme::kWarning, 8000);
  services_->signals->playSignal("alarme", max(kLeastVolume, services_->aiConfig->prefs().volume));
  services_->reminders->dismiss();
}

void AlertApp::onEnter() {
  enteredAt_ = millis();
  lastSound_ = 0;
  silent_ = later_ = false;
  mascot_.play(Mascot::Mood::kHappy);
  agent::LedShow show;
  show.effect = agent::LedShow::Effect::kBlink;
  services_->signals->showLeds(show, kRingMs);
}

void AlertApp::silence() {
  if (silent_) return;
  silent_ = true;
  services_->signals->stopSound();
  services_->signals->stopLeds();
}

void AlertApp::onExit() {
  silence();
  services_->reminders->dismiss();
}

void AlertApp::tick() {
  if (silent_) return;
  if (ringingFor() >= kRingMs) {
    silence();
    invalidate();
    return;
  }
  if (lastSound_ != 0 && millis() - lastSound_ < kSoundEveryMs) return;
  if (services_->signals->sounding()) return;
  lastSound_ = millis();
  services_->signals->playSignal("alarme", max(kLeastVolume, services_->aiConfig->prefs().volume));
}

bool AlertApp::handle(const InputEvent& event) {
  if (ringingFor() < kIgnoreInputMs) return true;
  switch (event.type) {
    case InputEventType::kRotateClockwise:
    case InputEventType::kRotateCounterClockwise:
      later_ = event.type == InputEventType::kRotateClockwise;
      invalidate();
      return true;
    case InputEventType::kPrimaryClick:
      if (later_) {
        const PString text = services_->reminders->current().text;
        services_->reminders->addIn(kSnoozeS, text.c_str());
        services_->apps->pop();
        services_->apps->toast("Aviso de novo em 5 minutos", theme::kGood);
        return true;
      }
      services_->apps->pop();
      return true;
    case InputEventType::kBackClick:
      services_->apps->pop();
      return true;
    default:
      return event.type != InputEventType::kBackLongPress;
  }
}

void AlertApp::draw(Gfx& gfx) {
  constexpr int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  gfx.canvas().fillRect(0, top, theme::kWidth, theme::kContentHeight, theme::kBackground);
  // The mascot jumps while it rings.
  if (!silent_ && !mascot_.animating()) mascot_.play(Mascot::Mood::kHappy);
  mascot_.draw(gfx, cx, top + 44, 3);

  const agent::Reminder& reminder = services_->reminders->current();
  const char* text = reminder.text.empty() ? "Acabou o tempo" : reminder.text.c_str();
  int16_t y = gfx.textBlock(text, cx, top + 48, theme::kWidth - 24, Font::kTitle, theme::kText, 2, TC_DATUM);
  // Late when the board was off at the time.
  const uint32_t now = services_->reminders->now();
  if (!reminder.uptime && now > reminder.due + 120) {
    const time_t due = reminder.due;
    struct tm local;
    localtime_r(&due, &local);
    char late[40];
    strftime(late, sizeof(late), "era para %d/%m às %H:%M", &local);
    if (y < theme::kHeight - 66) gfx.text(late, cx, y, Font::kSmall, theme::kWarning, TC_DATUM);
  }

  constexpr int16_t kButtonWidth = 120;
  constexpr int16_t kButtonHeight = 28;
  const int16_t buttonY = theme::kHeight - theme::kHintHeight - kButtonHeight - 4;
  for (uint8_t i = 0; i < 2; ++i) {
    const bool on = (i == 1) == later_;
    const int16_t x = i == 1 ? cx + 6 : cx - 6 - kButtonWidth;
    gfx.card(x, buttonY, kButtonWidth, kButtonHeight, on ? theme::kAccent : theme::kSurface,
             on ? theme::kAccent : theme::kBorder);
    gfx.text(i == 1 ? "Mais 5 min" : "Pronto", x + kButtonWidth / 2, buttonY + (kButtonHeight - gfx.height(Font::kBold)) / 2,
             Font::kBold, on ? theme::kAccentInk : theme::kTextMuted, TC_DATUM);
  }
  gfx.hint("gire: escolher · clique: confirmar");
}
