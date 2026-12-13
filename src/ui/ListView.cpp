#include "ui/ListView.h"

void ListView::reset(uint16_t count, uint16_t selected) {
  count_ = count;
  selected_ = count == 0 ? 0 : min<uint16_t>(selected, count - 1);
  highlight_ = selected_;
  scroll_ = 0;
  lastStep_ = millis();
}

void ListView::setCount(uint16_t count) {
  count_ = count;
  if (count_ == 0) {
    selected_ = 0;
  } else if (selected_ >= count_) {
    selected_ = count_ - 1;
  }
}

uint16_t ListView::count() const {
  return count_;
}

uint16_t ListView::selected() const {
  return selected_;
}

void ListView::select(uint16_t index, bool animate) {
  if (count_ == 0) return;
  selected_ = min<uint16_t>(index, count_ - 1);
  if (!animate) highlight_ = selected_;
}

bool ListView::handle(const InputEvent& event) {
  if (count_ == 0) return false;
  if (event.type == InputEventType::kRotateClockwise) {
    if (selected_ + 1 < count_) ++selected_;
    return true;
  }
  if (event.type == InputEventType::kRotateCounterClockwise) {
    if (selected_ > 0) --selected_;
    return true;
  }
  return false;
}

bool ListView::animating() const {
  return fabsf(highlight_ - selected_) > 0.01f;
}

void ListView::step(int16_t viewRows) {
  const uint32_t now = millis();
  const float dt = min(0.1f, (now - lastStep_) / 1000.0f);
  lastStep_ = now;
  const float k = min(1.0f, dt * 18.0f);
  highlight_ += (selected_ - highlight_) * k;
  if (fabsf(highlight_ - selected_) < 0.01f) highlight_ = selected_;

  // Keep the selection one row away from the edges when possible.
  float target = scroll_;
  if (selected_ < target + 1) target = selected_ - 1;
  if (selected_ > target + viewRows - 2) target = selected_ - viewRows + 2;
  target = constrain(target, 0.0f, max(0.0f, static_cast<float>(count_) - viewRows));
  scroll_ += (target - scroll_) * k;
  if (fabsf(target - scroll_) < 0.01f) scroll_ = target;
}

void ListView::draw(Gfx& gfx, int16_t top, int16_t height, const RowFn& row) {
  TFT_eSprite& c = gfx.canvas();
  const int16_t viewRows = height / kRowHeight;
  step(viewRows);
  if (count_ == 0) return;

  c.setViewport(0, top, theme::kWidth, height, false);
  const int16_t highlightY = top + static_cast<int16_t>((highlight_ - scroll_) * kRowHeight);
  gfx.card(6, highlightY + 1, theme::kWidth - 14, kRowHeight - 2, theme::kSurfaceHigh,
           theme::kSurfaceHigh, 7);
  c.fillSmoothRoundRect(6, highlightY + 7, 3, kRowHeight - 14, 1, theme::kAccent);

  const int16_t first = max(0, static_cast<int>(floorf(scroll_)));
  char scratch[48];
  for (int16_t i = first; i < count_ && i <= first + viewRows + 1; ++i) {
    const int16_t y = top + static_cast<int16_t>((i - scroll_) * kRowHeight);
    if (y > top + height || y + kRowHeight < top) continue;
    scratch[0] = '\0';
    const ListRow r = row(i, scratch, sizeof(scratch));
    const bool isSelected = i == selected_;
    int16_t textX = 16;
    if (r.hasIcon) {
      gfx.icon(r.icon, 26, y + kRowHeight / 2, 14,
               isSelected ? theme::kAccent : theme::kTextMuted,
               isSelected ? theme::kSurfaceHigh : theme::kBackground);
      textX = 42;
    }
    int16_t right = theme::kWidth - 16;
    if (r.chevron) {
      gfx.icon(Icon::kChevronRight, right - 4, y + kRowHeight / 2, 10, theme::kTextFaint,
               isSelected ? theme::kSurfaceHigh : theme::kBackground);
      right -= 14;
    }
    int16_t detailWidth = 0;
    if (r.detail != nullptr && r.detail[0] != '\0') {
      detailWidth = min<int16_t>(140, gfx.textWidth(r.detail, Font::kSmall));
      gfx.textFit(r.detail, right, y + 8, 140, Font::kSmall,
                  r.detailColor ? r.detailColor : theme::kTextMuted, TR_DATUM);
      detailWidth += 8;
    }
    gfx.textFit(r.title, textX, y + 5, right - detailWidth - textX, Font::kBody,
                r.titleColor ? r.titleColor : (isSelected ? theme::kText : theme::kTextMuted));
  }
  c.resetViewport();
  gfx.scrollbar(theme::kWidth - 5, top + 4, height - 8, count_ * kRowHeight,
                viewRows * kRowHeight, static_cast<int32_t>(scroll_ * kRowHeight));
}
