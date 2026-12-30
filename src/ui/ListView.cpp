#include "ui/ListView.h"

void ListView::reset(uint16_t count, uint16_t selected) {
  count_ = count;
  selected_ = count == 0 ? 0 : min<uint16_t>(selected, count - 1);
  highlight_ = selected_;
  scroll_ = 0;
  nudge_ = 0;
  lastStep_ = millis();
  moved();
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
  moved();
}

void ListView::moved() {
  selectedAt_ = millis();
  overflow_ = 0;
}

bool ListView::handle(const InputEvent& event) {
  if (count_ == 0) return false;
  if (event.type == InputEventType::kRotateClockwise) {
    if (selected_ + 1 < count_) {
      ++selected_;
      moved();
    } else {
      nudge_ = -5.0f;
    }
    return true;
  }
  if (event.type == InputEventType::kRotateCounterClockwise) {
    if (selected_ > 0) {
      --selected_;
      moved();
    } else {
      nudge_ = 5.0f;
    }
    return true;
  }
  return false;
}

namespace {
constexpr uint32_t kMarqueeWaitMs = 900;   // before it starts, and at the end
constexpr uint32_t kMarqueeMsPerPx = 22;
constexpr uint32_t kMarqueeBackMs = 260;

uint32_t marqueeTotal(int16_t overflow) {
  return 2 * kMarqueeWaitMs + overflow * kMarqueeMsPerPx + kMarqueeBackMs;
}

int16_t marqueeOffset(int16_t overflow, uint32_t elapsed) {
  if (elapsed < kMarqueeWaitMs) return 0;
  elapsed -= kMarqueeWaitMs;
  const uint32_t run = overflow * kMarqueeMsPerPx;
  if (elapsed < run) return static_cast<int16_t>(elapsed / kMarqueeMsPerPx);
  elapsed -= run;
  if (elapsed < kMarqueeWaitMs) return overflow;
  elapsed -= kMarqueeWaitMs;
  if (elapsed >= kMarqueeBackMs) return 0;
  return static_cast<int16_t>(overflow * (1.0f - ease::outCubic(elapsed / static_cast<float>(kMarqueeBackMs))));
}
}  // namespace

bool ListView::animating() const {
  if (fabsf(highlight_ - selected_) > 0.01f || nudge_ != 0.0f) return true;
  return overflow_ > 0 && millis() - selectedAt_ < marqueeTotal(overflow_) + 60;
}

void ListView::step(int16_t viewRows) {
  const uint32_t now = millis();
  const float dt = min(0.1f, (now - lastStep_) / 1000.0f);
  lastStep_ = now;
  // Exponential approach, independent of the frame rate.
  const float k = 1.0f - expf(-dt * 20.0f);
  highlight_ += (selected_ - highlight_) * k;
  if (fabsf(highlight_ - selected_) < 0.01f) highlight_ = selected_;
  nudge_ *= expf(-dt * 16.0f);
  if (fabsf(nudge_) < 0.4f) nudge_ = 0.0f;

  // Keep the selection one row away from the edges when possible.
  float target = scroll_;
  if (selected_ < target + 1) target = selected_ - 1;
  if (selected_ > target + viewRows - 2) target = selected_ - viewRows + 2;
  target = constrain(target, 0.0f, max(0.0f, static_cast<float>(count_) - viewRows));
  scroll_ += (target - scroll_) * k;
  if (fabsf(target - scroll_) < 0.01f) scroll_ = target;
}

void ListView::draw(Gfx& gfx, int16_t top, int16_t height, const RowFn& row) {
  Canvas& c = gfx.canvas();
  const int16_t viewRows = height / kRowHeight;
  step(viewRows);
  if (count_ == 0) return;

  constexpr int16_t kLeft = 8;
  constexpr int16_t kRight = theme::kWidth - 10;
  c.setViewport(0, top, theme::kWidth, height, false);
  const float origin = top - scroll_ * kRowHeight + nudge_;
  const int16_t highlightY = static_cast<int16_t>(lroundf(origin + highlight_ * kRowHeight));
  c.fillSmoothRoundRect(kLeft, highlightY + 1, kRight - kLeft, kRowHeight - 2, 8, theme::kSurfaceHigh);

  const int16_t first = max(0, static_cast<int>(floorf(scroll_)) - 1);
  char scratch[48];
  for (int16_t i = first; i < count_ && i <= first + viewRows + 2; ++i) {
    const int16_t y = static_cast<int16_t>(lroundf(origin + i * kRowHeight));
    if (y > top + height || y + kRowHeight < top) continue;
    scratch[0] = '\0';
    const ListRow r = row(i, scratch, sizeof(scratch));
    const bool isSelected = i == selected_;
    int16_t textX = kLeft + 12;
    if (r.hasIcon) {
      gfx.icon(r.icon, kLeft + 18, y + kRowHeight / 2, 16,
               isSelected ? theme::kAccent : r.titleColor ? r.titleColor : theme::kTextMuted);
      textX = kLeft + 34;
    }
    int16_t right = kRight - 10;
    if (r.chevron) {
      gfx.icon(Icon::kChevronRight, right - 4, y + kRowHeight / 2, 14,
               isSelected ? theme::kTextMuted : theme::kTextFaint);
      right -= 16;
    }
    int16_t detailWidth = 0;
    if (r.detail != nullptr && r.detail[0] != '\0') {
      const int16_t titleWidth = gfx.textWidth(r.title, Font::kBody);
      // The value may use what the title leaves, and at least 140 pixels.
      const int16_t room = max<int16_t>(140, right - textX - titleWidth - 10);
      detailWidth = min<int16_t>(room, gfx.textWidth(r.detail, Font::kSmall));
      gfx.textFit(r.detail, right, y + 7, room, Font::kSmall,
                  r.detailColor ? r.detailColor : theme::kTextMuted, TR_DATUM);
      detailWidth += 10;
    }
    const int16_t room = right - detailWidth - textX;
    const uint16_t color = r.titleColor ? r.titleColor : theme::kText;
    if (isSelected) {
      const int16_t width = gfx.textWidth(r.title, Font::kBody);
      overflow_ = max<int16_t>(0, width - room);
      const int16_t shift =
          overflow_ > 0 ? marqueeOffset(overflow_, millis() - selectedAt_) : 0;
      if (shift > 0) {
        c.setViewport(textX, top, room, height, false);
        gfx.text(r.title, textX - shift, y + 3, Font::kBody, color);
        c.setViewport(0, top, theme::kWidth, height, false);
        continue;
      }
    }
    gfx.textFit(r.title, textX, y + 3, room, Font::kBody, color);
  }
  c.resetViewport();
  gfx.scrollbar(theme::kWidth - 5, top + 4, height - 8, count_ * kRowHeight,
                viewRows * kRowHeight, static_cast<int32_t>(scroll_ * kRowHeight));
}
