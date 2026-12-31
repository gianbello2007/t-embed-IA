#include "apps/RemindersApp.h"

#include "core/AppManager.h"
#include "services/ReminderService.h"

namespace {
constexpr uint16_t kMaxMinutes = 24 * 60;

// Fine steps for short timers, long ones for the rest.
uint16_t stepFrom(uint16_t minutes, bool up) {
  const uint16_t from = up ? minutes : minutes - 1;
  return from < 10 ? 1 : from < 60 ? 5 : from < 180 ? 15 : 60;
}
}  // namespace

void RemindersApp::onEnter() {
  setting_ = false;
  list_.reset(1);
  refresh();
}

void RemindersApp::onResume() { refresh(); }

void RemindersApp::refresh() {
  revision_ = services_->reminders->revision();
  confirmDelete_ = -1;
  list_.setCount(static_cast<uint16_t>(1 + max<size_t>(1, services_->reminders->all().size())));
  invalidate();
}

void RemindersApp::startTimer() {
  char label[24];
  snprintf(label, sizeof(label), "Timer de %u min", minutes_);
  if (services_->reminders->addIn(minutes_ * 60u, label) == 0) {
    services_->apps->toast("Já há lembretes demais: apague algum", theme::kError);
    return;
  }
  setting_ = false;
  refresh();
  services_->apps->toast("Timer iniciado", theme::kGood);
}

bool RemindersApp::handle(const InputEvent& event) {
  if (setting_) {
    switch (event.type) {
      case InputEventType::kRotateClockwise:
        minutes_ = min<uint16_t>(kMaxMinutes, minutes_ + stepFrom(minutes_, true));
        break;
      case InputEventType::kRotateCounterClockwise:
        if (minutes_ > 1) minutes_ -= min<uint16_t>(minutes_ - 1, stepFrom(minutes_, false));
        break;
      case InputEventType::kPrimaryClick:
        startTimer();
        return true;
      case InputEventType::kBackClick:
        setting_ = false;
        break;
      default:
        return false;
    }
    invalidate();
    return true;
  }
  if (list_.handle(event)) {
    confirmDelete_ = -1;
    invalidate();
    return true;
  }
  const PVector<agent::Reminder>& all = services_->reminders->all();
  const uint16_t row = list_.selected();
  const bool reminder = row >= 1 && static_cast<size_t>(row - 1) < all.size();
  switch (event.type) {
    case InputEventType::kPrimaryClick:
      if (row == 0) {
        setting_ = true;
        invalidate();
      } else if (reminder && confirmDelete_ == static_cast<int16_t>(row)) {
        services_->reminders->remove(all[row - 1].id);
        refresh();
        services_->apps->toast("Lembrete apagado");
      } else if (reminder) {
        services_->apps->toast("Segure para apagar");
      }
      return true;
    case InputEventType::kPrimaryLongPress:
      if (reminder) {
        confirmDelete_ = static_cast<int16_t>(row);
        invalidate();
      }
      return true;
    default:
      return false;
  }
}

void RemindersApp::tick() {
  if (services_->reminders->revision() != revision_) refresh();
  if (millis() / 1000 != lastSecond_) {
    lastSecond_ = millis() / 1000;
    invalidate();
  }
}

void RemindersApp::drawTimer(Gfx& gfx) {
  constexpr int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  char time[16];
  if (minutes_ < 60) {
    snprintf(time, sizeof(time), "%u min", minutes_);
  } else {
    snprintf(time, sizeof(time), "%u h %02u", minutes_ / 60, minutes_ % 60);
  }
  gfx.text("Avisar daqui a", cx, top + 20, Font::kBody, theme::kTextMuted, TC_DATUM);
  gfx.text(time, cx, top + 44, Font::kDisplay, theme::kAccent, TC_DATUM);
  const uint32_t now = services_->reminders->now();
  if (now != 0) {
    const time_t due = now + minutes_ * 60;
    struct tm local;
    localtime_r(&due, &local);
    char at[24];
    strftime(at, sizeof(at), "às %H:%M", &local);
    gfx.text(at, cx, top + 88, Font::kSmall, theme::kTextFaint, TC_DATUM);
  }
  gfx.hint("gire: tempo · clique: iniciar · botão: voltar");
}

void RemindersApp::draw(Gfx& gfx) {
  gfx.canvas().fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  if (setting_) {
    drawTimer(gfx);
    return;
  }
  list_.draw(gfx, theme::kContentTop + 2, theme::kContentHeight - 2, [this](uint16_t i, char* s, size_t n) {
    ListRow r;
    r.hasIcon = true;
    const PVector<agent::Reminder>& all = services_->reminders->all();
    if (i == 0) {
      r.title = "Novo timer";
      r.icon = Icon::kPlus;
      r.titleColor = theme::kAccent;
      return r;
    }
    if (static_cast<size_t>(i - 1) >= all.size()) {
      r.title = "Nada marcado. Peça no Chat: “me avise às 18h”";
      r.icon = Icon::kChat;
      r.titleColor = theme::kTextFaint;
      return r;
    }
    const agent::Reminder& reminder = all[i - 1];
    r.title = reminder.text.empty() ? "Timer" : reminder.text.c_str();
    r.icon = reminder.repeat != agent::Repeat::kNone ? Icon::kRefresh : Icon::kClock;
    if (confirmDelete_ == static_cast<int16_t>(i)) {
      snprintf(s, n, "pressione para apagar");
      r.detailColor = theme::kError;
    } else {
      services_->reminders->whenLabel(reminder, s, n);
    }
    r.detail = s;
    return r;
  });
}
