#include "ui/Gfx.h"

#include "ui/Icons.h"
#include "ui/fonts/FontBody.h"
#include "ui/fonts/FontBold.h"
#include "ui/fonts/FontClock.h"
#include "ui/fonts/FontDisplay.h"
#include "ui/fonts/FontHeading.h"
#include "ui/fonts/FontMono.h"
#include "ui/fonts/FontSmall.h"
#include "ui/fonts/FontTitle.h"

static_assert(kIconCount == kIconMaskCount, "enum Icon and tools/gen_icons.mjs differ");

namespace {
const FontData& dataOf(Font font) {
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
    case Font::kHeading:
      return FontHeading;
    case Font::kDisplay:
      return FontDisplay;
  }
  return FontBody;
}

// Glyph of a character, or nullptr.  All fonts hold 0x21..0x7E without gaps
// except the clock digits, so ASCII is a direct hit most of the time.
const FontGlyph* find(const FontData& font, uint32_t code) {
  if (code > 0xFFFF) return nullptr;
  const uint32_t guess = code - 0x21;
  if (guess < font.count && font.glyphs[guess].code == code) return &font.glyphs[guess];
  int32_t lo = 0;
  int32_t hi = static_cast<int32_t>(font.count) - 1;
  while (lo <= hi) {
    const int32_t mid = (lo + hi) / 2;
    const uint16_t value = font.glyphs[mid].code;
    if (value == code) return &font.glyphs[mid];
    if (value < code) {
      lo = mid + 1;
    } else {
      hi = mid - 1;
    }
  }
  return nullptr;
}

constexpr const char* kEllipsis = "\xE2\x80\xA6";  // …
constexpr const char* kSeparator = " \xC2\xB7 ";    // " · "
}  // namespace

bool Gfx::begin(TFT_eSPI& tft) {
  tft_ = &tft;
  // 2 x 106 KB in PSRAM.
  if (!frame_.create(theme::kWidth, theme::kHeight)) {
    Serial.println("UI: sem memoria para o quadro");
    return false;
  }
  if (!shown_.create(theme::kWidth, theme::kHeight)) {
    Serial.println("UI: sem memoria para o espelho da tela; quadros inteiros e sem transicoes");
  }
  frame_.fillSprite(theme::kBackground);
  return true;
}

bool Gfx::ready() const {
  return frame_.width() > 0;
}

Canvas& Gfx::canvas() {
  return frame_;
}

// ------------------------------------------------------------------ text

bool Gfx::hasGlyph(Font font, uint32_t codepoint) {
  return codepoint == ' ' || find(dataOf(font), codepoint) != nullptr;
}

int16_t Gfx::advance(Font font, uint32_t codepoint) {
  const FontData& data = dataOf(font);
  if (codepoint == ' ') return data.space;
  const FontGlyph* glyph = find(data, codepoint);
  return glyph != nullptr ? glyph->advance : data.space + 1;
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
  return dataOf(font).height;
}

int16_t Gfx::textWidth(const char* text, Font font) {
  return measure(text, strlen(text), font);
}

void Gfx::textN(const char* text, size_t length, int16_t x, int16_t y, Font font, uint16_t color) {
  const FontData& data = dataOf(font);
  size_t index = 0;
  while (index < length) {
    const uint32_t code = utf8::decode(text, length, index);
    if (code == ' ') {
      x += data.space;
      continue;
    }
    const FontGlyph* glyph = find(data, code);
    if (glyph == nullptr) {
      x += data.space + 1;
      continue;
    }
    frame_.mask8(data.alpha + glyph->offset, x + glyph->dx, y + glyph->dy, glyph->width, glyph->height, color);
    x += glyph->advance;
  }
}

void Gfx::text(const char* text, int16_t x, int16_t y, Font font, uint16_t color, uint8_t datum) {
  const size_t length = strlen(text);
  if (datum == TC_DATUM) {
    x -= measure(text, length, font) / 2;
  } else if (datum == TR_DATUM) {
    x -= measure(text, length, font);
  }
  textN(text, length, x, y, font, color);
}

void Gfx::textFit(const char* text, int16_t x, int16_t y, int16_t maxWidth, Font font,
                  uint16_t color, uint8_t datum) {
  const size_t length = strlen(text);
  const int16_t width = measure(text, length, font);
  if (width <= maxWidth) {
    this->text(text, x, y, font, color, datum);
    return;
  }
  const int16_t dots = textWidth(kEllipsis, font);
  int16_t used = 0;
  size_t index = 0;
  size_t cut = 0;
  int16_t cutWidth = 0;
  while (index < length) {
    const uint32_t code = utf8::decode(text, length, index);
    const int16_t w = advance(font, code);
    if (used + w > maxWidth - dots) break;
    used += w;
    if (code != ' ') {
      cut = index;
      cutWidth = used;
    }
  }
  if (datum == TC_DATUM) {
    x -= (cutWidth + dots) / 2;
  } else if (datum == TR_DATUM) {
    x -= cutWidth + dots;
  }
  textN(text, cut, x, y, font, color);
  textN(kEllipsis, 3, x + cutWidth, y, font, color);
}

size_t Gfx::wrapLine(const char* text, Font font, int16_t maxWidth, char* out,
                     size_t outSize) {
  size_t length = 0;  // up to the end of this line of text
  while (text[length] != '\0' && text[length] != '\n') ++length;
  int32_t width = 0;
  size_t index = 0;
  size_t used = 0;
  size_t lastSpaceIndex = 0;  // in `text`, just after the space
  size_t lastSpaceUsed = 0;   // in `out`, before the space
  out[0] = '\0';
  while (index < length) {
    size_t next = index;
    const uint32_t code = utf8::decode(text, length, next);
    const size_t bytes = next - index;
    if (used + bytes + 1 >= outSize) break;
    width += advance(font, code);
    if (width > maxWidth && used > 0) {
      out[used] = '\0';
      if (lastSpaceIndex > 0) {
        out[lastSpaceUsed] = '\0';
        return lastSpaceIndex;
      }
      return index;  // a single word wider than the line: hard break
    }
    if (code == ' ') {
      lastSpaceIndex = next;
      lastSpaceUsed = used;
    }
    memcpy(out + used, text + index, bytes);
    used += bytes;
    out[used] = '\0';
    index = next;
  }
  if (text[index] == '\n') return index + 1;
  return index;
}

int16_t Gfx::textBlock(const char* text, int16_t x, int16_t y, int16_t maxWidth, Font font, uint16_t color,
                       uint8_t maxLines, uint8_t datum) {
  char line[160];
  const int16_t step = height(font);
  size_t used = 0;
  for (uint8_t i = 0; i < maxLines && text[used] != '\0'; ++i) {
    if (i + 1 == maxLines) {
      textFit(text + used, x, y, maxWidth, font, color, datum);  // the rest, cut with "…"
      return y + step;
    }
    const size_t taken = wrapLine(text + used, font, maxWidth, line, sizeof(line));
    if (taken == 0) break;
    this->text(line, x, y, font, color, datum);
    used += taken;
    y += step;
  }
  return y;
}

// ---------------------------------------------------------------- shapes

void Gfx::card(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t fill, uint16_t border,
               int16_t radius) {
  frame_.fillSmoothRoundRect(x, y, w, h, radius, fill);
  if (border != fill) frame_.drawRoundRect(x, y, w, h, radius, border);
}

void Gfx::pill(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t fill) {
  frame_.fillSmoothRoundRect(x, y, w, h, h / 2.0f, fill);
}

void Gfx::icon(Icon icon, int16_t cx, int16_t cy, int16_t size, uint16_t color, uint16_t) {
  uint8_t best = 0;
  for (uint8_t i = 1; i < kIconSizeCount; ++i) {
    if (abs(kIconSizes[i] - size) <= abs(kIconSizes[best] - size)) best = i;
  }
  const int16_t n = kIconSizes[best];
  frame_.mask4(kIconAlpha + kIconOffsets[static_cast<uint8_t>(icon)][best], cx - n / 2, cy - n / 2, n, n, color);
}

void Gfx::spinner(int16_t cx, int16_t cy, int16_t radius, uint16_t color, uint16_t) {
  if (radius <= 9) {
    spark(cx, cy, radius + 1, color);
    return;
  }
  const uint32_t now = millis();
  const uint32_t start = (now / 3) % 360;
  // The arc grows and shrinks while it turns.
  const uint32_t sweep = 70 + static_cast<uint32_t>(50 * (1 + sinf(now / 420.0f)));
  frame_.drawSmoothArc(cx, cy, radius, radius - 0.5f, 0, 360, theme::kSurfaceHigh);
  frame_.drawSmoothArc(cx, cy, radius + 0.5f, radius - 2.0f, start, start + sweep, color);
}

void Gfx::spark(float cx, float cy, float radius, uint16_t color, bool moving) {
  constexpr uint8_t kRays = 8;
  const float t = moving ? millis() / 1000.0f : 0.0f;
  const float turn = moving ? t * 0.9f : 0.0f;
  const float width = max(1.3f, radius * 0.2f);
  for (uint8_t i = 0; i < kRays; ++i) {
    const float angle = turn + i * (2.0f * static_cast<float>(PI) / kRays);
    // Opposite rays breathe together, so it stays round at small sizes.
    const float reach = moving ? 0.84f + 0.16f * sinf(t * 6.0f + (i % (kRays / 2)) * 1.57f) : (i % 2 == 0 ? 1.0f : 0.84f);
    frame_.drawWideLine(cx, cy, cx + cosf(angle) * radius * reach, cy + sinf(angle) * radius * reach, width, color);
  }
}

void Gfx::progress(int16_t x, int16_t y, int16_t w, int16_t h, float value, uint16_t fill,
                   uint16_t track) {
  value = constrain(value, 0.0f, 1.0f);
  pill(x, y, w, h, track);
  const int16_t filled = static_cast<int16_t>(w * value);
  if (filled > 0) pill(x, y, max(filled, h), h, fill);
}

void Gfx::scrollbar(int16_t x, int16_t y, int16_t h, int32_t contentHeight, int32_t viewHeight,
                    int32_t offset) {
  if (contentHeight <= viewHeight || h <= 0) return;
  const int16_t thumb = max<int16_t>(14, h * viewHeight / contentHeight);
  const int32_t range = contentHeight - viewHeight;
  const int16_t top = y + (h - thumb) * constrain(offset, 0, range) / range;
  frame_.fillSmoothRoundRect(x, top, 2, thumb, 1, theme::kTextFaint);
}

// ---------------------------------------------------------- shared pieces

void Gfx::headerCard(int16_t y, Icon icon, const char* title, const char* detail, uint16_t accent,
                     uint16_t detailColor, int16_t reservedRight) {
  card(8, y, theme::kWidth - 16, kHeaderCardHeight, theme::kSurface, theme::kSurface);
  this->icon(icon, 28, y + kHeaderCardHeight / 2, 20, accent);
  const int16_t room = theme::kWidth - 16 - 50 - reservedRight;
  if (detail == nullptr || detail[0] == '\0') {
    textFit(title, 48, y + 9, room, Font::kBold, theme::kText);
    return;
  }
  textFit(title, 48, y + 1, room, Font::kBold, theme::kText);
  textFit(detail, 48, y + 20, room, Font::kSmall, detailColor);
}

int16_t Gfx::badge(const char* text, int16_t x, int16_t y, uint16_t fill, uint16_t ink, uint8_t datum) {
  const int16_t w = textWidth(text, Font::kSmall) + 14;
  if (datum == TR_DATUM) x -= w;
  if (datum == TC_DATUM) x -= w / 2;
  pill(x, y, w, 17, fill);
  this->text(text, x + 7, y + 1, Font::kSmall, ink);
  return w;
}

int16_t Gfx::hintWidth(const char* text, bool draw, int16_t x, int16_t y) {
  const int16_t start = x;
  while (*text != '\0') {
    const char* end = strstr(text, kSeparator);
    const size_t length = end != nullptr ? static_cast<size_t>(end - text) : strlen(text);
    const char* colon = static_cast<const char*>(memchr(text, ':', length));
    size_t from = 0;
    if (colon != nullptr) {
      const size_t key = static_cast<size_t>(colon - text);
      const int16_t w = measure(text, key, Font::kSmall) + 8;
      if (draw) {
        frame_.fillSmoothRoundRect(x, y, w, 15, 4, theme::kSurface);
        textN(text, key, x + 4, y, Font::kSmall, theme::kTextMuted);
      }
      x += w + 5;
      from = key + 1;
      while (from < length && text[from] == ' ') ++from;
    }
    if (draw) textN(text + from, length - from, x, y, Font::kSmall, theme::kTextFaint);
    x += measure(text + from, length - from, Font::kSmall);
    if (end == nullptr) break;
    text = end + strlen(kSeparator);
    x += 11;
  }
  return x - start;
}

void Gfx::hint(const char* text, int16_t y, uint8_t datum, int16_t x, int16_t maxWidth) {
  y += 1;
  const int16_t width = hintWidth(text, false, 0, y);
  if (width > maxWidth) {
    textFit(text, x, y, maxWidth, Font::kSmall, theme::kTextFaint, datum);
    return;
  }
  if (datum == TC_DATUM) x -= width / 2;
  if (datum == TR_DATUM) x -= width;
  hintWidth(text, true, x, y);
}

// ---------------------------------------------------------------- output

void Gfx::pushRect(int16_t x, int16_t y, int16_t w, int16_t h) {
  ++changes_;
  tft_->setAddrWindow(x, y, w, h);
  if (w == theme::kWidth) {
    tft_->pushPixels(frame_.row(y), static_cast<uint32_t>(w) * h);
  } else {
    for (int16_t j = 0; j < h; ++j) tft_->pushPixels(frame_.row(y + j) + x, w);
  }
}

void Gfx::present() {
  tft_->startWrite();
  if (!shownValid_ || shown_.width() == 0) {
    pushRect(0, 0, theme::kWidth, theme::kHeight);
    if (shown_.width() > 0) {
      memcpy(shown_.pixels(), frame_.pixels(), static_cast<size_t>(theme::kWidth) * theme::kHeight * 2);
      shownValid_ = true;
    }
    tft_->endWrite();
    return;
  }
  // Runs of changed rows, each sent as one rectangle; up to kGap unchanged
  // rows join two runs (opening a window costs about as much as a few rows).
  constexpr int16_t kGap = 2;
  constexpr int16_t kWords = theme::kWidth / 2;
  int16_t top = -1, bottom = 0, left = 0, right = 0;
  for (int16_t y = 0; y <= theme::kHeight; ++y) {
    int16_t lo = kWords, hi = -1;
    if (y < theme::kHeight) {
      const uint32_t* now = reinterpret_cast<const uint32_t*>(frame_.row(y));
      const uint32_t* old = reinterpret_cast<const uint32_t*>(shown_.row(y));
      lo = 0;
      while (lo < kWords && now[lo] == old[lo]) ++lo;
      if (lo < kWords) {
        hi = kWords - 1;
        while (now[hi] == old[hi]) --hi;
        memcpy(shown_.pixels() + static_cast<int32_t>(y) * theme::kWidth + lo * 2, now + lo,
               static_cast<size_t>(hi - lo + 1) * 4);
      }
    }
    if (hi >= 0) {
      if (top < 0) {
        top = y;
        left = lo;
        right = hi;
      } else {
        left = min(left, lo);
        right = max(right, hi);
      }
      bottom = y;
    } else if (top >= 0 && (y - bottom > kGap || y == theme::kHeight)) {
      pushRect(left * 2, top, (right - left + 1) * 2, bottom - top + 1);
      top = -1;
    }
  }
  tft_->endWrite();
}

void Gfx::presentSlide(int16_t offset, bool forward, int16_t top) {
  constexpr int16_t W = theme::kWidth;
  offset = constrain(offset, 0, W);
  // `over`: the deeper screen, on top; `under`: moves a third as fast.
  const Canvas& over = forward ? frame_ : shown_;
  const Canvas& under = forward ? shown_ : frame_;
  const int16_t edge = forward ? W - offset : offset;
  const int16_t drift = (W - edge) / 3;
  constexpr int16_t kShadow = 12;
  ++changes_;
  uint32_t aligned[W / 2];
  uint16_t* line = reinterpret_cast<uint16_t*>(aligned);
  tft_->startWrite();
  tft_->setAddrWindow(0, 0, W, theme::kHeight);
  if (top > 0) tft_->pushPixels(frame_.row(0), static_cast<uint32_t>(W) * top);
  for (int16_t y = top; y < theme::kHeight; ++y) {
    if (edge > 0) {
      const int16_t first = min<int16_t>(edge, W - drift);
      memcpy(line, under.row(y) + drift, static_cast<size_t>(first) * 2);
      for (int16_t x = first; x < edge; ++x) line[x] = line[first - 1];
      // Soft shadow at the edge of the upper screen.
      for (int16_t i = 1; i <= kShadow && edge - i >= 0; ++i) {
        const uint16_t c = static_cast<uint16_t>((line[edge - i] << 8) | (line[edge - i] >> 8));
        const uint16_t d = Canvas::alphaBlend(static_cast<uint8_t>(110 * (kShadow - i + 1) / kShadow), 0, c);
        line[edge - i] = static_cast<uint16_t>((d << 8) | (d >> 8));
      }
    }
    if (edge < W) memcpy(line + edge, over.row(y), static_cast<size_t>(W - edge) * 2);
    tft_->pushPixels(line, W);
  }
  tft_->endWrite();
  // The panel no longer matches shown_, which keeps the old screen until the
  // transition ends with a full present().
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
