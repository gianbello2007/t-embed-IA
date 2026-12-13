#include "ui/Gfx.h"

#include "ui/fonts/FontBody.h"
#include "ui/fonts/FontBold.h"
#include "ui/fonts/FontClock.h"
#include "ui/fonts/FontMono.h"
#include "ui/fonts/FontSmall.h"
#include "ui/fonts/FontTitle.h"

namespace {
TFT_eSprite* activeFrame = nullptr;

// Smooth fonts blend their edges with the pixel already in the sprite, so
// text looks right on cards, bubbles and highlights alike.
uint16_t readBackground(uint16_t x, uint16_t y) {
  return activeFrame != nullptr ? activeFrame->readPixel(x, y) : theme::kBackground;
}

const uint8_t* fontData(Font font) {
  switch (font) {
    case Font::kSmall:
      return FontSmall;
    case Font::kBody:
      return FontBody;
    case Font::kTitle:
      return FontTitle;
    case Font::kMono:
      return FontMono;
    case Font::kBold:
      return FontBold;
    case Font::kClock:
      return FontClock;
  }
  return FontBody;
}
uint32_t be32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

// Glyph advances parsed from the .vlw arrays (header: 6 x int32; then 7 x
// int32 per glyph, sorted by code point).  Code points below 256 are cached.
struct FontTable {
  const uint8_t* data{nullptr};
  uint16_t count{0};
  int16_t space{4};
  int16_t height{0};
  int16_t latin[256];
  bool ready{false};
};
FontTable tables[kFontCount];

FontTable& table(Font font) {
  FontTable& t = tables[static_cast<uint8_t>(font)];
  if (t.ready) return t;
  t.data = fontData(font);
  t.count = static_cast<uint16_t>(be32(t.data));
  const int32_t ascent = static_cast<int32_t>(be32(t.data + 16));
  const int32_t descent = static_cast<int32_t>(be32(t.data + 20));
  t.space = static_cast<int16_t>((ascent + descent) * 2 / 7);
  for (int16_t& value : t.latin) value = -1;
  for (uint16_t i = 0; i < t.count; ++i) {
    const uint8_t* g = t.data + 24 + static_cast<size_t>(i) * 28;
    const uint32_t code = be32(g);
    if (code >= 256) break;
    t.latin[code] = static_cast<uint8_t>(be32(g + 12));
  }
  t.ready = true;
  return t;
}

// Advance of a glyph, or -1 when the font has no such glyph.
int16_t lookup(FontTable& t, uint32_t code) {
  if (code < 256) return t.latin[code];
  int32_t lo = 0;
  int32_t hi = static_cast<int32_t>(t.count) - 1;
  while (lo <= hi) {
    const int32_t mid = (lo + hi) / 2;
    const uint8_t* g = t.data + 24 + static_cast<size_t>(mid) * 28;
    const uint32_t value = be32(g);
    if (value == code) return static_cast<uint8_t>(be32(g + 12));
    if (value < code) {
      lo = mid + 1;
    } else {
      hi = mid - 1;
    }
  }
  return -1;
}
}  // namespace

bool Gfx::begin(TFT_eSPI& tft) {
  tft_ = &tft;
  frame_ = new TFT_eSprite(&tft);
  previous_ = new TFT_eSprite(&tft);
  frame_->setColorDepth(16);
  previous_->setColorDepth(16);
  // 2 x 106 KB, placed in PSRAM by TFT_eSPI when PSRAM is present.
  if (frame_->createSprite(theme::kWidth, theme::kHeight) == nullptr) {
    Serial.println("UI: sem memoria para o quadro");
    return false;
  }
  if (previous_->createSprite(theme::kWidth, theme::kHeight) == nullptr) {
    Serial.println("UI: sem memoria para transicoes; seguem sem animacao");
    delete previous_;
    previous_ = nullptr;
  }
  activeFrame = frame_;
  frame_->setCallback(readBackground);
  frame_->fillSprite(theme::kBackground);
  for (uint8_t i = 0; i < kFontCount; ++i) {
    FontTable& t = table(static_cast<Font>(i));
    setFont(static_cast<Font>(i));
    t.height = frame_->fontHeight();
  }
  return true;
}

bool Gfx::hasGlyph(Font font, uint32_t codepoint) {
  if (codepoint == ' ') return true;
  return lookup(table(font), codepoint) >= 0;
}

int16_t Gfx::advance(Font font, uint32_t codepoint) {
  FontTable& t = table(font);
  if (codepoint == ' ') return t.space;
  const int16_t value = lookup(t, codepoint);
  return value >= 0 ? value : t.space + 1;
}

int16_t Gfx::measure(const char* text, size_t length, Font font) {
  int32_t width = 0;
  size_t index = 0;
  while (index < length) {
    width += advance(font, utf8::decode(text, length, index));
  }
  return static_cast<int16_t>(width);
}

int16_t Gfx::height(Font font) {
  FontTable& t = table(font);
  if (t.height == 0) {
    setFont(font);
    t.height = frame_->fontHeight();
  }
  return t.height;
}

void Gfx::textN(const char* text, size_t length, int16_t x, int16_t y, Font font,
                uint16_t color) {
  char buffer[192];
  while (length > 0) {
    // Split on a character boundary so long runs still draw completely.
    size_t take = min(length, sizeof(buffer) - 1);
    while (take < length && take > 0 && (static_cast<uint8_t>(text[take]) & 0xC0) == 0x80) --take;
    if (take == 0) break;
    memcpy(buffer, text, take);
    buffer[take] = '\0';
    this->text(buffer, x, y, font, color);
    x += measure(text, take, font);
    text += take;
    length -= take;
  }
}

bool Gfx::ready() const {
  return frame_ != nullptr;
}

TFT_eSprite& Gfx::canvas() {
  return *frame_;
}

void Gfx::setFont(Font font) {
  if (loaded_ == static_cast<int8_t>(font)) {
    return;
  }
  if (loaded_ >= 0) {
    frame_->unloadFont();
  }
  frame_->loadFont(fontData(font));
  loaded_ = static_cast<int8_t>(font);
}

int16_t Gfx::lineHeight(Font font) {
  setFont(font);
  return frame_->fontHeight();
}

int16_t Gfx::textWidth(const char* text, Font font) {
  setFont(font);
  return frame_->textWidth(text);
}

void Gfx::text(const char* text, int16_t x, int16_t y, Font font, uint16_t color,
               uint8_t datum) {
  setFont(font);
  frame_->setTextDatum(datum);
  frame_->setTextColor(color, theme::kBackground, false);
  frame_->drawString(text, x, y);
}

void Gfx::textFit(const char* text, int16_t x, int16_t y, int16_t maxWidth, Font font,
                  uint16_t color, uint8_t datum) {
  setFont(font);
  if (frame_->textWidth(text) <= maxWidth) {
    this->text(text, x, y, font, color, datum);
    return;
  }
  static const char kEllipsis[] = "\xE2\x80\xA6";  // …
  const int16_t budget = maxWidth - frame_->textWidth(kEllipsis);
  char buffer[160];
  size_t used = 0;
  size_t index = 0;
  while (text[index] != '\0') {
    const uint8_t length = utf8::length(static_cast<uint8_t>(text[index]));
    if (used + length + 4 >= sizeof(buffer)) break;
    memcpy(buffer + used, text + index, length);
    buffer[used + length] = '\0';
    if (frame_->textWidth(buffer) > budget) {
      buffer[used] = '\0';
      break;
    }
    used += length;
    index += length;
  }
  while (used > 0 && buffer[used - 1] == ' ') --used;
  memcpy(buffer + used, kEllipsis, sizeof(kEllipsis));
  this->text(buffer, x, y, font, color, datum);
}

size_t Gfx::wrapLine(const char* text, Font font, int16_t maxWidth, char* out,
                     size_t outSize) {
  setFont(font);
  size_t index = 0;
  size_t used = 0;
  size_t lastSpaceIndex = 0;  // in `text`, just after the space
  size_t lastSpaceUsed = 0;   // in `out`, before the space
  out[0] = '\0';
  while (text[index] != '\0' && text[index] != '\n') {
    const uint8_t length = utf8::length(static_cast<uint8_t>(text[index]));
    if (used + length + 1 >= outSize) break;
    memcpy(out + used, text + index, length);
    out[used + length] = '\0';
    if (frame_->textWidth(out) > maxWidth && used > 0) {
      out[used] = '\0';
      if (lastSpaceIndex > 0) {
        out[lastSpaceUsed] = '\0';
        return lastSpaceIndex;
      }
      return index;  // a single word wider than the line: hard break
    }
    if (text[index] == ' ') {
      lastSpaceIndex = index + 1;
      lastSpaceUsed = used;
    }
    used += length;
    index += length;
  }
  if (text[index] == '\n') return index + 1;
  return index;
}

void Gfx::card(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t fill, uint16_t border,
               int16_t radius) {
  if (border != fill) {
    frame_->fillSmoothRoundRect(x, y, w, h, radius, border);
    frame_->fillSmoothRoundRect(x + 1, y + 1, w - 2, h - 2, radius - 1, fill);
  } else {
    frame_->fillSmoothRoundRect(x, y, w, h, radius, fill);
  }
}

void Gfx::pill(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t fill) {
  frame_->fillSmoothRoundRect(x, y, w, h, h / 2, fill);
}

void Gfx::icon(Icon icon, int16_t cx, int16_t cy, int16_t size, uint16_t color, uint16_t bg) {
  TFT_eSprite& c = *frame_;
  const float u = size / 16.0f;  // icons are designed on a 16x16 grid
  const float x0 = cx - 8 * u;
  const float y0 = cy - 8 * u;
  const float stroke = max(1.5f, 1.4f * u);
  auto P = [&](float gx, float gy, float& px, float& py) {
    px = x0 + gx * u;
    py = y0 + gy * u;
  };
  auto line = [&](float ax, float ay, float bx, float by) {
    float pax, pay, pbx, pby;
    P(ax, ay, pax, pay);
    P(bx, by, pbx, pby);
    c.drawWideLine(pax, pay, pbx, pby, stroke, color, bg);
  };
  auto outlineRect = [&](float ax, float ay, float w, float h, float r) {
    float px, py;
    P(ax, ay, px, py);
    c.fillSmoothRoundRect(px, py, w * u, h * u, r * u, color, bg);
    c.fillSmoothRoundRect(px + stroke, py + stroke, w * u - 2 * stroke, h * u - 2 * stroke,
                          max(0.0f, r * u - stroke), bg, color);
  };
  auto dot = [&](float gx, float gy, float r) {
    float px, py;
    P(gx, gy, px, py);
    c.fillSmoothCircle(px, py, r * u, color, bg);
  };
  auto tri = [&](float ax, float ay, float bx, float by, float qx, float qy) {
    float pax, pay, pbx, pby, pqx, pqy;
    P(ax, ay, pax, pay);
    P(bx, by, pbx, pby);
    P(qx, qy, pqx, pqy);
    c.fillTriangle(pax, pay, pbx, pby, pqx, pqy, color);
  };

  switch (icon) {
    case Icon::kChat:
      outlineRect(1, 2, 14, 10, 3.5f);
      tri(4, 11, 8, 11, 4, 15);
      dot(5, 7, 1.1f);
      dot(8, 7, 1.1f);
      dot(11, 7, 1.1f);
      break;
    case Icon::kTerminal:
      outlineRect(1, 2, 14, 12, 2.5f);
      line(4, 6, 6.5f, 8);
      line(6.5f, 8, 4, 10);
      line(8, 10.5f, 12, 10.5f);
      break;
    case Icon::kFolder:
      outlineRect(1, 4, 14, 10, 2);
      line(1.8f, 4.5f, 2.5f, 2.5f);
      line(2.5f, 2.5f, 6, 2.5f);
      line(6, 2.5f, 7.5f, 4.5f);
      break;
    case Icon::kEditor:
      outlineRect(2, 1, 10, 14, 2);
      line(4.5f, 5, 9.5f, 5);
      line(4.5f, 8, 8, 8);
      line(9, 14, 15, 8);
      line(15, 8, 13.5f, 6.5f);
      break;
    case Icon::kUsb:
      line(8, 1.5f, 8, 13);
      dot(8, 13.5f, 1.8f);
      tri(8, 0.5f, 6.5f, 3, 9.5f, 3);
      line(8, 9, 4.5f, 6.5f);
      line(4.5f, 6.5f, 4.5f, 5);
      dot(4.5f, 4.5f, 1.2f);
      line(8, 10.5f, 11.5f, 8);
      line(11.5f, 8, 11.5f, 6);
      break;
    case Icon::kCode:
      line(5, 4, 1.5f, 8);
      line(1.5f, 8, 5, 12);
      line(11, 4, 14.5f, 8);
      line(14.5f, 8, 11, 12);
      line(9.5f, 3, 6.5f, 13);
      break;
    case Icon::kLab:
      line(6, 1.5f, 10, 1.5f);
      line(6.8f, 1.5f, 6.8f, 6);
      line(9.2f, 1.5f, 9.2f, 6);
      line(6.8f, 6, 2.5f, 13.5f);
      line(9.2f, 6, 13.5f, 13.5f);
      line(2.5f, 13.8f, 13.5f, 13.8f);
      line(4.5f, 10.5f, 11.5f, 10.5f);
      break;
    case Icon::kSettings: {
      for (uint8_t i = 0; i < 8; ++i) {
        const float a = i * PI / 4;
        line(8 + cosf(a) * 4.5f, 8 + sinf(a) * 4.5f, 8 + cosf(a) * 7.2f, 8 + sinf(a) * 7.2f);
      }
      float px, py;
      P(8, 8, px, py);
      c.fillSmoothCircle(px, py, 5.2f * u, color, bg);
      c.fillSmoothCircle(px, py, 2.2f * u, bg, color);
      break;
    }
    case Icon::kSystem:
      outlineRect(1, 2, 14, 12, 2.5f);
      line(3, 8.5f, 5.5f, 8.5f);
      line(5.5f, 8.5f, 7, 5);
      line(7, 5, 9, 11.5f);
      line(9, 11.5f, 10.5f, 8.5f);
      line(10.5f, 8.5f, 13, 8.5f);
      break;
    case Icon::kWifi: {
      float px, py;
      P(8, 13, px, py);
      for (uint8_t ring = 0; ring < 3; ++ring) {
        const float r = (4.0f + ring * 3.5f) * u;
        c.drawSmoothArc(px, py, r, r - stroke, 135, 225, color, bg, true);
      }
      dot(8, 12.5f, 1.4f);
      break;
    }
    case Icon::kKeyboard:
      outlineRect(0.5f, 3.5f, 15, 9, 2);
      for (uint8_t i = 0; i < 4; ++i) dot(3.5f + i * 3, 6.5f, 0.8f);
      line(4.5f, 9.5f, 11.5f, 9.5f);
      break;
    case Icon::kAi:
      tri(8, 0.5f, 6.3f, 8, 9.7f, 8);
      tri(8, 15.5f, 6.3f, 8, 9.7f, 8);
      tri(0.5f, 8, 8, 6.3f, 8, 9.7f);
      tri(15.5f, 8, 8, 6.3f, 8, 9.7f);
      tri(13, 1, 12.2f, 3, 13.8f, 3);
      tri(13, 5, 12.2f, 3, 13.8f, 3);
      break;
    case Icon::kBattery:
      outlineRect(0.5f, 4, 13, 8, 2);
      line(14.5f, 6.5f, 14.5f, 9.5f);
      break;
    case Icon::kSd:
      line(4, 1.5f, 13, 1.5f);
      line(13, 1.5f, 13, 14.5f);
      line(13, 14.5f, 3, 14.5f);
      line(3, 14.5f, 3, 4.5f);
      line(3, 4.5f, 4, 1.5f);
      line(6, 4, 6, 6.5f);
      line(8.5f, 4, 8.5f, 6.5f);
      line(11, 4, 11, 6.5f);
      break;
    case Icon::kMic:
      outlineRect(5.5f, 0.5f, 5, 9.5f, 2.5f);
      line(3, 7.5f, 3.5f, 10);
      line(3.5f, 10, 8, 12.5f);
      line(8, 12.5f, 12.5f, 10);
      line(12.5f, 10, 13, 7.5f);
      line(8, 12.5f, 8, 15);
      break;
    case Icon::kSend:
      tri(1, 8, 15, 1.5f, 15, 14.5f);
      break;
    case Icon::kCheck:
      line(2.5f, 8.5f, 6, 12);
      line(6, 12, 13.5f, 4);
      break;
    case Icon::kCross:
      line(3.5f, 3.5f, 12.5f, 12.5f);
      line(12.5f, 3.5f, 3.5f, 12.5f);
      break;
    case Icon::kChevronRight:
      line(6, 3, 11, 8);
      line(11, 8, 6, 13);
      break;
    case Icon::kChevronLeft:
      line(10, 3, 5, 8);
      line(5, 8, 10, 13);
      break;
    case Icon::kPlus:
      line(8, 2.5f, 8, 13.5f);
      line(2.5f, 8, 13.5f, 8);
      break;
    case Icon::kTrash:
      line(2, 4, 14, 4);
      line(6, 4, 6.5f, 1.8f);
      line(6.5f, 1.8f, 9.5f, 1.8f);
      line(9.5f, 1.8f, 10, 4);
      line(3.5f, 4, 4.5f, 14.5f);
      line(4.5f, 14.5f, 11.5f, 14.5f);
      line(11.5f, 14.5f, 12.5f, 4);
      break;
    case Icon::kPlay:
      tri(4, 2, 4, 14, 14, 8);
      break;
    case Icon::kInfo: {
      float px, py;
      P(8, 8, px, py);
      c.fillSmoothCircle(px, py, 7.5f * u, color, bg);
      c.fillSmoothCircle(px, py, 7.5f * u - stroke, bg, color);
      line(8, 7, 8, 11.5f);
      dot(8, 4.5f, 1.1f);
      break;
    }
  }
}

void Gfx::spinner(int16_t cx, int16_t cy, int16_t radius, uint16_t color, uint16_t bg) {
  const uint32_t start = (millis() / 3) % 360;
  const uint32_t end = start + 100;
  if (end <= 360) {
    frame_->drawSmoothArc(cx, cy, radius, radius - 2, start, end, color, bg, true);
  } else {
    frame_->drawSmoothArc(cx, cy, radius, radius - 2, start, 360, color, bg, false);
    frame_->drawSmoothArc(cx, cy, radius, radius - 2, 0, end - 360, color, bg, true);
  }
}

void Gfx::progress(int16_t x, int16_t y, int16_t w, int16_t h, float value, uint16_t fill,
                   uint16_t track) {
  value = constrain(value, 0.0f, 1.0f);
  pill(x, y, w, h, track);
  const int16_t filled = static_cast<int16_t>(w * value);
  if (filled >= h) pill(x, y, filled, h, fill);
}

void Gfx::scrollbar(int16_t x, int16_t y, int16_t h, int32_t contentHeight, int32_t viewHeight,
                    int32_t offset) {
  if (contentHeight <= viewHeight || h <= 0) return;
  const int16_t thumb = max<int16_t>(12, h * viewHeight / contentHeight);
  const int32_t range = contentHeight - viewHeight;
  const int16_t top = y + (h - thumb) * constrain(offset, 0, range) / range;
  frame_->fillSmoothRoundRect(x, top, 3, thumb, 1, theme::kTextFaint);
}

void Gfx::snapshot() {
  if (previous_ == nullptr) return;
  memcpy(previous_->getPointer(), frame_->getPointer(),
         static_cast<size_t>(theme::kWidth) * theme::kHeight * 2);
}

void Gfx::present() {
  frame_->pushSprite(0, 0);
}

void Gfx::presentSlide(int16_t offset, bool forward) {
  if (previous_ == nullptr) {
    present();
    return;
  }
  // forward: new screen enters from the right; back: from the left.
  if (forward) {
    previous_->pushSprite(-offset, 0);
    frame_->pushSprite(theme::kWidth - offset, 0);
  } else {
    previous_->pushSprite(offset, 0);
    frame_->pushSprite(offset - theme::kWidth, 0);
  }
}

namespace ease {
float outCubic(float t) {
  t = constrain(t, 0.0f, 1.0f) - 1.0f;
  return t * t * t + 1.0f;
}

float inOutCubic(float t) {
  t = constrain(t, 0.0f, 1.0f);
  return t < 0.5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2;
}

float progress(uint32_t startMs, uint16_t durationMs) {
  if (durationMs == 0) return 1.0f;
  return constrain(static_cast<float>(millis() - startMs) / durationMs, 0.0f, 1.0f);
}
}  // namespace ease

namespace utf8 {
uint8_t length(uint8_t lead) {
  if (lead < 0x80) return 1;
  if ((lead & 0xE0) == 0xC0) return 2;
  if ((lead & 0xF0) == 0xE0) return 3;
  if ((lead & 0xF8) == 0xF0) return 4;
  return 1;
}

size_t previous(const char* text, size_t index) {
  if (index == 0) return 0;
  do {
    --index;
  } while (index > 0 && (static_cast<uint8_t>(text[index]) & 0xC0) == 0x80);
  return index;
}

uint32_t decode(const char* text, size_t length, size_t& index) {
  const uint8_t lead = static_cast<uint8_t>(text[index]);
  if (lead < 0x80) {
    ++index;
    return lead;
  }
  uint8_t extra = 0;
  uint32_t code = 0;
  if ((lead & 0xE0) == 0xC0) {
    extra = 1;
    code = lead & 0x1F;
  } else if ((lead & 0xF0) == 0xE0) {
    extra = 2;
    code = lead & 0x0F;
  } else if ((lead & 0xF8) == 0xF0) {
    extra = 3;
    code = lead & 0x07;
  } else {
    ++index;
    return 0xFFFD;
  }
  if (index + extra >= length) {
    ++index;
    return 0xFFFD;
  }
  for (uint8_t i = 1; i <= extra; ++i) {
    const uint8_t next = static_cast<uint8_t>(text[index + i]);
    if ((next & 0xC0) != 0x80) {
      ++index;
      return 0xFFFD;
    }
    code = (code << 6) | (next & 0x3F);
  }
  index += extra + 1;
  return code;
}

uint8_t encode(uint32_t code, char* out) {
  if (code < 0x80) {
    out[0] = static_cast<char>(code);
    return 1;
  }
  if (code < 0x800) {
    out[0] = static_cast<char>(0xC0 | (code >> 6));
    out[1] = static_cast<char>(0x80 | (code & 0x3F));
    return 2;
  }
  if (code < 0x10000) {
    out[0] = static_cast<char>(0xE0 | (code >> 12));
    out[1] = static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out[2] = static_cast<char>(0x80 | (code & 0x3F));
    return 3;
  }
  out[0] = static_cast<char>(0xF0 | (code >> 18));
  out[1] = static_cast<char>(0x80 | ((code >> 12) & 0x3F));
  out[2] = static_cast<char>(0x80 | ((code >> 6) & 0x3F));
  out[3] = static_cast<char>(0x80 | (code & 0x3F));
  return 4;
}

size_t count(const char* text) {
  size_t n = 0;
  for (size_t i = 0; text[i] != '\0'; i += length(static_cast<uint8_t>(text[i]))) ++n;
  return n;
}
}  // namespace utf8
