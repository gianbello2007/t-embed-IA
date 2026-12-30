#include "ui/Sheet.h"

void Sheet::open(const char* heading) {
  count_ = 0;
  heading_[0] = '\0';
  if (heading != nullptr) snprintf(heading_, sizeof(heading_), "%s", heading);
  open_ = true;
  openedAt_ = millis();
  list_.reset(0);
}

bool Sheet::add(int id, Icon icon, const char* title, const char* detail, uint16_t color) {
  if (count_ >= kMaxItems) return false;
  Item& item = items_[count_++];
  item.id = id;
  item.icon = icon;
  snprintf(item.title, sizeof(item.title), "%s", title);
  snprintf(item.detail, sizeof(item.detail), "%s", detail != nullptr ? detail : "");
  item.color = color;
  list_.setCount(count_);
  return true;
}

int Sheet::handle(const InputEvent& event) {
  if (!open_) return kIgnored;
  if (list_.handle(event)) return kConsumed;
  switch (event.type) {
    case InputEventType::kPrimaryClick:
      if (count_ == 0) return kConsumed;
      open_ = false;
      return items_[list_.selected()].id;
    case InputEventType::kBackClick:
    case InputEventType::kBackLongPress:
      open_ = false;
      return kClosed;
    default:
      return kConsumed;
  }
}

bool Sheet::animating() const {
  return open_ && (millis() - openedAt_ < theme::kSheetMs + 40 || list_.animating());
}

void Sheet::draw(Gfx& gfx) {
  if (!open_) return;
  const float t = ease::outCubic(ease::progress(openedAt_, theme::kSheetMs));
  constexpr int16_t kPad = 6;
  const int16_t headingHeight = heading_[0] != '\0' ? 25 : 0;
  const int16_t maxHeight = theme::kContentHeight - 4;
  const int16_t listHeight =
      min<int16_t>(count_ * ListView::kRowHeight, maxHeight - headingHeight - 2 * kPad);
  const int16_t height = listHeight + headingHeight + 2 * kPad;
  const int16_t top = theme::kHeight - static_cast<int16_t>(height * t);

  overlay::scrim(gfx, t);
  gfx.card(0, top, theme::kWidth, height + 14, theme::kSurface, theme::kSurface, 14);
  int16_t y = top + kPad;
  if (headingHeight > 0) {
    gfx.textFit(heading_, 20, y + 1, theme::kWidth - 40, Font::kHeading, theme::kText);
    y += headingHeight;
  }
  list_.draw(gfx, y, listHeight, [this](uint16_t i, char*, size_t) {
    const Item& item = items_[i];
    ListRow r;
    r.title = item.title;
    r.icon = item.icon;
    r.hasIcon = true;
    r.titleColor = item.color;
    if (item.detail[0] != '\0') r.detail = item.detail;
    return r;
  });
}

namespace overlay {

void scrim(Gfx& gfx, float strength) {
  gfx.canvas().blendRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::rgb(8, 6, 4),
                         static_cast<uint8_t>(150 * constrain(strength, 0.0f, 1.0f)));
}

void card(Gfx& gfx, const char* title, const char* line1, const char* line2, float progress,
          uint16_t accent) {
  scrim(gfx);
  const int16_t w = 264;
  const int16_t h = (progress >= 0.0f ? 88 : 72) - (line2 == nullptr ? 16 : 0);
  const int16_t x = (theme::kWidth - w) / 2;
  const int16_t y = theme::kContentTop + (theme::kContentHeight - h) / 2 - 4;
  gfx.card(x, y, w, h, theme::kSurface, theme::kBorder, 12);
  gfx.textFit(title, x + 16, y + 9, w - 32, Font::kHeading, theme::kText);
  if (line1 != nullptr) gfx.textFit(line1, x + 16, y + 33, w - 32, Font::kSmall, theme::kTextMuted);
  if (line2 != nullptr) gfx.textFit(line2, x + 16, y + 49, w - 32, Font::kSmall, theme::kTextFaint);
  if (progress >= 0.0f) {
    gfx.progress(x + 16, y + h - 17, w - 32, 5, min(1.0f, progress), accent, theme::kSurfaceHigh);
  }
}

}  // namespace overlay
