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
  return open_ && (millis() - openedAt_ < 220 || list_.animating());
}

void Sheet::draw(Gfx& gfx) {
  if (!open_) return;
  TFT_eSprite& c = gfx.canvas();
  const float t = ease::outCubic(ease::progress(openedAt_, 200));
  const int16_t headingHeight = heading_[0] != '\0' ? 18 : 0;
  const int16_t maxHeight = theme::kContentHeight - 10;
  const int16_t listHeight =
      min<int16_t>(count_ * ListView::kRowHeight, maxHeight - headingHeight - 10);
  const int16_t height = listHeight + headingHeight + 10;
  const int16_t top = theme::kHeight - static_cast<int16_t>((height + 4) * t);

  // Dim the content behind the sheet.
  for (int16_t y = theme::kContentTop; y < top; y += 2) {
    c.drawFastHLine(0, y, theme::kWidth, theme::kBackground);
  }
  gfx.card(6, top, theme::kWidth - 12, height + 8, theme::kSurface, theme::kBorder, 10);
  int16_t y = top + 5;
  if (headingHeight > 0) {
    gfx.textFit(heading_, 16, y + 1, theme::kWidth - 32, Font::kSmall, theme::kTextMuted);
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

void card(Gfx& gfx, const char* title, const char* line1, const char* line2, float progress,
          uint16_t accent) {
  TFT_eSprite& c = gfx.canvas();
  for (int16_t y = theme::kContentTop; y < theme::kHeight; y += 2) {
    c.drawFastHLine(0, y, theme::kWidth, theme::kBackground);
  }
  const int16_t w = 260;
  const int16_t h = progress >= 0.0f ? 86 : 72;
  const int16_t x = (theme::kWidth - w) / 2;
  const int16_t y = theme::kContentTop + (theme::kContentHeight - h) / 2;
  gfx.card(x, y, w, h, theme::kSurface, theme::kBorder, 10);
  gfx.textFit(title, x + 14, y + 10, w - 28, Font::kBold, theme::kText);
  if (line1 != nullptr) gfx.textFit(line1, x + 14, y + 32, w - 28, Font::kSmall, theme::kTextMuted);
  if (line2 != nullptr) gfx.textFit(line2, x + 14, y + 48, w - 28, Font::kSmall, theme::kTextFaint);
  if (progress >= 0.0f) {
    gfx.progress(x + 14, y + h - 18, w - 28, 6, min(1.0f, progress), accent, theme::kSurfaceHigh);
  }
}

}  // namespace overlay
