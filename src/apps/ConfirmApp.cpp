#include "apps/ConfirmApp.h"

#include "core/AppManager.h"

namespace {
constexpr int16_t kViewTop = theme::kContentTop + 4;
constexpr int16_t kViewBottom = theme::kHeight - theme::kHintHeight - 2;
constexpr int16_t kViewHeight = kViewBottom - kViewTop;
constexpr int16_t kSide = 12;
constexpr size_t kMaxPreview = 6000;
constexpr uint32_t kIgnoreInputMs = 500;  // a press meant for the screen that was open
}  // namespace

void ConfirmApp::ask(const char* title, const char* detail, PString&& preview, const char* previewName) {
  title_.assign(title);
  detail_.assign(detail);
  preview_ = std::move(preview);
  previewName_.assign(previewName);
  answer_ = Answer::kPending;
  askedAt_ = millis();
  selected_ = 0;
  seeing_ = withdrawn_ = false;
  scroll_ = scrollTarget_ = 0;
}

void ConfirmApp::withdraw() {
  if (answer_ == Answer::kPending) answer_ = Answer::kNo;
  withdrawn_ = true;
}

void ConfirmApp::onEnter() {
  view_.clear();
  if (preview_.empty()) return;
  if (preview_.size() > kMaxPreview) {
    size_t cut = kMaxPreview;
    while (cut > 0 && (static_cast<uint8_t>(preview_[cut]) & 0xC0) == 0x80) --cut;
    char rest[48];
    snprintf(rest, sizeof(rest), "\n… (mais %u KB)", static_cast<unsigned>((preview_.size() - cut) / 1024 + 1));
    preview_.resize(cut);
    preview_ += rest;
  }
  view_.layout(*services_->gfx, preview_.data(), preview_.size(), theme::kWidth - 2 * kSide, false);
}

void ConfirmApp::onExit() {
  if (answer_ == Answer::kPending) answer_ = Answer::kNo;  // home button, screen closed
  view_.clear();
  preview_.clear();
}

void ConfirmApp::close(Answer answer) {
  answer_ = answer;
  services_->apps->pop();
}

void ConfirmApp::tick() {
  if (withdrawn_ || timedOut()) {
    withdrawn_ = false;
    services_->apps->pop();  // onExit() turns a pending answer into "no"
  }
}

bool ConfirmApp::handle(const InputEvent& event) {
  if (millis() - askedAt_ < kIgnoreInputMs) return true;
  const int8_t turned = event.type == InputEventType::kRotateClockwise          ? 1
                        : event.type == InputEventType::kRotateCounterClockwise ? -1
                                                                                : 0;
  if (seeing_) {
    if (turned != 0) {
      const float end = max<int16_t>(0, view_.height() - kViewHeight);
      scrollTarget_ = constrain(scrollTarget_ + turned * 36.0f, 0.0f, end);
    } else if (event.type == InputEventType::kPrimaryClick || event.type == InputEventType::kBackClick) {
      seeing_ = false;
    } else {
      return event.type != InputEventType::kBackLongPress;
    }
    invalidate();
    return true;
  }
  if (turned != 0) {
    selected_ = static_cast<uint8_t>(constrain(selected_ + turned, 0, buttons() - 1));
    invalidate();
    return true;
  }
  switch (event.type) {
    case InputEventType::kPrimaryClick:
      if (button(selected_) == kSee) {
        seeing_ = true;
        invalidate();
      } else {
        close(button(selected_) == kDo ? Answer::kYes : Answer::kNo);
      }
      return true;
    case InputEventType::kBackClick:
      close(Answer::kNo);
      return true;
    default:
      return event.type != InputEventType::kBackLongPress;
  }
}

void ConfirmApp::draw(Gfx& gfx) {
  constexpr int16_t cx = theme::kWidth / 2;
  Canvas& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  if (seeing_) {
    scroll_ += (scrollTarget_ - scroll_) * 0.35f;
    if (fabsf(scrollTarget_ - scroll_) < 0.5f) scroll_ = scrollTarget_;
    c.fillSmoothRoundRect(4, kViewTop - 2, theme::kWidth - 8, kViewHeight + 2, 8, theme::kCodeBackground);
    c.setViewport(0, kViewTop, theme::kWidth, kViewHeight - 2, false);
    view_.draw(gfx, kSide, kViewTop + 3 - static_cast<int16_t>(scroll_), kViewTop, kViewBottom - 2, theme::kText);
    c.resetViewport();
    gfx.scrollbar(theme::kWidth - 8, kViewTop + 2, kViewHeight - 6, view_.height(), kViewHeight,
                  static_cast<int32_t>(scroll_));
    gfx.hint("gire: rolar · clique: voltar");
    return;
  }
  constexpr int16_t kButtonHeight = 28;
  const int16_t top = theme::kContentTop;
  gfx.text("Posso fazer isto?", cx, top + 6, Font::kTitle, theme::kText, TC_DATUM);
  const int16_t y = gfx.textBlock(title_.c_str(), cx, top + 36, theme::kWidth - 32, Font::kBody, theme::kWarning, 2,
                                  TC_DATUM);
  gfx.textBlock(detail_.c_str(), cx, y + 2, theme::kWidth - 32, Font::kSmall, theme::kTextMuted, 1, TC_DATUM);
  const int16_t buttonY = theme::kHeight - theme::kHintHeight - kButtonHeight - 4;
  const uint8_t count = buttons();
  const int16_t width = count == 3 ? 92 : 120;
  constexpr int16_t kGap = 10;
  int16_t x = cx - (count * width + (count - 1) * kGap) / 2;
  for (uint8_t i = 0; i < count; ++i, x += width + kGap) {
    const Button which = button(i);
    const bool on = i == selected_;
    gfx.card(x, buttonY, width, kButtonHeight, on ? theme::kAccent : theme::kSurface,
             on ? theme::kAccent : theme::kBorder);
    gfx.text(which == kCancel ? "Cancelar" : which == kSee ? previewName_.c_str() : "Fazer", x + width / 2,
             buttonY + (kButtonHeight - gfx.height(Font::kBold)) / 2, Font::kBold,
             on ? theme::kAccentInk : theme::kTextMuted, TC_DATUM);
  }
  gfx.hint("gire: escolher · clique: confirmar");
}
