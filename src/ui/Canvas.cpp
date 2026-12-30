#include "ui/Canvas.h"

#include <esp_heap_caps.h>
#include <math.h>

namespace {
// RGB565 spread over 32 bits, so the three channels blend in one multiply.
constexpr uint32_t kSpread = 0x07E0F81F;

inline uint32_t spread(uint16_t c) { return (static_cast<uint32_t>(c) | (static_cast<uint32_t>(c) << 16)) & kSpread; }
inline uint16_t join(uint32_t s) { return static_cast<uint16_t>(s | (s >> 16)); }

// `fg` already spread; `level` 0..32.
inline uint16_t mix(uint32_t fg, uint16_t bg, uint32_t level) {
  const uint32_t b = spread(bg);
  return join(((((fg - b) * level) >> 5) + b) & kSpread);
}

// 8-bit alpha to 0..32.
inline uint32_t levelOf(uint32_t alpha) { return (alpha + 4) >> 3; }

inline float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
inline int16_t lowest(float v) { return static_cast<int16_t>(floorf(v)); }
inline int16_t highest(float v) { return static_cast<int16_t>(ceilf(v)); }
}  // namespace

bool Canvas::create(int16_t width, int16_t height) {
  const size_t bytes = static_cast<size_t>(width) * height * 2;
  void* memory = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (memory == nullptr) return false;
  memset(memory, 0, bytes);
  pixels_ = static_cast<uint16_t*>(memory);
  width_ = width;
  height_ = height;
  resetViewport();
  return true;
}

void Canvas::setViewport(int16_t x, int16_t y, int16_t w, int16_t h, bool) {
  clipX0_ = max<int16_t>(0, x);
  clipY0_ = max<int16_t>(0, y);
  clipX1_ = min<int16_t>(width_, x + w);
  clipY1_ = min<int16_t>(height_, y + h);
}

void Canvas::resetViewport() {
  clipX0_ = clipY0_ = 0;
  clipX1_ = width_;
  clipY1_ = height_;
}

bool Canvas::clip(int16_t& x, int16_t& y, int16_t& w, int16_t& h) const {
  const int32_t x1 = min<int32_t>(static_cast<int32_t>(x) + w, clipX1_);
  const int32_t y1 = min<int32_t>(static_cast<int32_t>(y) + h, clipY1_);
  if (x < clipX0_) x = clipX0_;
  if (y < clipY0_) y = clipY0_;
  if (x1 <= x || y1 <= y) return false;
  w = static_cast<int16_t>(x1 - x);
  h = static_cast<int16_t>(y1 - y);
  return true;
}

uint16_t Canvas::alphaBlend(uint8_t alpha, uint16_t fg, uint16_t bg) {
  return mix(spread(fg), bg, levelOf(alpha));
}

void Canvas::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  if (!clip(x, y, w, h)) return;
  const uint16_t c = swap(color);
  uint16_t* first = pixels_ + static_cast<int32_t>(y) * width_ + x;
  for (int16_t i = 0; i < w; ++i) first[i] = c;
  uint16_t* line = first;
  for (int16_t j = 1; j < h; ++j) {
    line += width_;
    memcpy(line, first, static_cast<size_t>(w) * 2);
  }
}

void Canvas::drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  fillRect(x, y, w, 1, color);
  fillRect(x, y + h - 1, w, 1, color);
  fillRect(x, y + 1, 1, h - 2, color);
  fillRect(x + w - 1, y + 1, 1, h - 2, color);
}

void Canvas::drawPixel(int16_t x, int16_t y, uint16_t color) {
  if (x < clipX0_ || x >= clipX1_ || y < clipY0_ || y >= clipY1_) return;
  pixels_[static_cast<int32_t>(y) * width_ + x] = swap(color);
}

uint16_t Canvas::readPixel(int16_t x, int16_t y) const {
  if (x < 0 || x >= width_ || y < 0 || y >= height_) return 0;
  return swap(pixels_[static_cast<int32_t>(y) * width_ + x]);
}

void Canvas::cover(int16_t x, int16_t y, uint16_t color, float coverage) {
  if (coverage <= 0.02f || x < clipX0_ || x >= clipX1_ || y < clipY0_ || y >= clipY1_) return;
  uint16_t& p = pixels_[static_cast<int32_t>(y) * width_ + x];
  if (coverage >= 0.98f) {
    p = swap(color);
    return;
  }
  p = swap(mix(spread(color), swap(p), static_cast<uint32_t>(coverage * 32.0f + 0.5f)));
}

void Canvas::fillSmoothRoundRect(float x, float y, float w, float h, float radius, uint16_t color, uint32_t) {
  const int16_t left = static_cast<int16_t>(lroundf(x));
  const int16_t top = static_cast<int16_t>(lroundf(y));
  const int16_t width = static_cast<int16_t>(lroundf(w));
  const int16_t height = static_cast<int16_t>(lroundf(h));
  if (width <= 0 || height <= 0) return;
  const float r = max(0.0f, min(radius, min(width, height) * 0.5f));
  const int16_t band = highest(r);
  fillRect(left, top + band, width, height - 2 * band, color);
  for (int16_t j = 0; j < band; ++j) {
    const int16_t upper = top + j;
    const int16_t lower = top + height - 1 - j;
    const float dy = r - (j + 0.5f);
    // Columns whose coverage is partial, then the solid span between them.
    int16_t solid = 0;
    for (; solid < band; ++solid) {
      const float dx = r - (solid + 0.5f);
      const float coverage = clamp01(r + 0.5f - sqrtf(dx * dx + dy * dy));
      if (coverage >= 0.98f) break;
      cover(left + solid, upper, color, coverage);
      cover(left + width - 1 - solid, upper, color, coverage);
      if (lower != upper) {
        cover(left + solid, lower, color, coverage);
        cover(left + width - 1 - solid, lower, color, coverage);
      }
    }
    fillRect(left + solid, upper, width - 2 * solid, 1, color);
    if (lower != upper) fillRect(left + solid, lower, width - 2 * solid, 1, color);
  }
}

void Canvas::drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t radius, uint16_t color,
                           float stroke) {
  const int16_t r = max<int16_t>(0, min<int16_t>(radius, min(w, h) / 2));
  const int16_t s = max<int16_t>(1, static_cast<int16_t>(lroundf(stroke)));
  fillRect(x + r, y, w - 2 * r, s, color);
  fillRect(x + r, y + h - s, w - 2 * r, s, color);
  fillRect(x, y + r, s, h - 2 * r, color);
  fillRect(x + w - s, y + r, s, h - 2 * r, color);
  for (int16_t j = 0; j < r; ++j) {
    for (int16_t i = 0; i < r; ++i) {
      const float dx = r - (i + 0.5f);
      const float dy = r - (j + 0.5f);
      const float d = sqrtf(dx * dx + dy * dy);
      const float coverage = min(clamp01(r + 0.5f - d), clamp01(d - (r - stroke) + 0.5f));
      if (coverage <= 0.02f) continue;
      cover(x + i, y + j, color, coverage);
      cover(x + w - 1 - i, y + j, color, coverage);
      cover(x + i, y + h - 1 - j, color, coverage);
      cover(x + w - 1 - i, y + h - 1 - j, color, coverage);
    }
  }
}

// Circles, lines and arcs take pixel centres as integer coordinates, like
// TFT_eSPI.
void Canvas::fillSmoothCircle(float cx, float cy, float radius, uint16_t color, uint32_t) {
  const float reach = radius + 0.5f;
  const int16_t y0 = max<int16_t>(clipY0_, lowest(cy - reach));
  const int16_t y1 = min<int16_t>(clipY1_ - 1, highest(cy + reach));
  for (int16_t y = y0; y <= y1; ++y) {
    const float dy = y - cy;
    const float outer2 = reach * reach - dy * dy;
    if (outer2 <= 0.0f) continue;
    const float outer = sqrtf(outer2);
    const float solidRadius = radius - 0.5f;
    const float inner2 = solidRadius * solidRadius - dy * dy;
    const float inner = solidRadius > 0.0f && inner2 > 0.0f ? sqrtf(inner2) : -1.0f;
    const int16_t x0 = lowest(cx - outer);
    const int16_t x1 = highest(cx + outer);
    const int16_t s0 = inner >= 0.0f ? highest(cx - inner) : x1 + 1;
    const int16_t s1 = inner >= 0.0f ? lowest(cx + inner) : x1;
    for (int16_t x = x0; x < s0 && x <= x1; ++x) {
      const float dx = x - cx;
      cover(x, y, color, clamp01(reach - sqrtf(dx * dx + dy * dy)));
    }
    if (s1 >= s0) {
      fillRect(s0, y, s1 - s0 + 1, 1, color);
      for (int16_t x = s1 + 1; x <= x1; ++x) {
        const float dx = x - cx;
        cover(x, y, color, clamp01(reach - sqrtf(dx * dx + dy * dy)));
      }
    }
  }
}

void Canvas::drawCircle(float cx, float cy, float radius, uint16_t color, float stroke) {
  drawSmoothArc(cx, cy, radius, radius - stroke, 0, 360, color);
}

void Canvas::drawWideLine(float ax, float ay, float bx, float by, float width, uint16_t color, uint32_t) {
  const float r = width * 0.5f;
  const float reach = r + 0.5f;
  const int16_t x0 = max<int16_t>(clipX0_, lowest(min(ax, bx) - reach));
  const int16_t x1 = min<int16_t>(clipX1_ - 1, highest(max(ax, bx) + reach));
  const int16_t y0 = max<int16_t>(clipY0_, lowest(min(ay, by) - reach));
  const int16_t y1 = min<int16_t>(clipY1_ - 1, highest(max(ay, by) + reach));
  const float vx = bx - ax;
  const float vy = by - ay;
  const float length2 = vx * vx + vy * vy;
  const float inverse = length2 > 0.0f ? 1.0f / length2 : 0.0f;
  for (int16_t y = y0; y <= y1; ++y) {
    for (int16_t x = x0; x <= x1; ++x) {
      const float px = x - ax;
      const float py = y - ay;
      const float t = clamp01((px * vx + py * vy) * inverse);
      const float dx = px - vx * t;
      const float dy = py - vy * t;
      const float d2 = dx * dx + dy * dy;
      if (d2 >= reach * reach) continue;
      cover(x, y, color, clamp01(reach - sqrtf(d2)));
    }
  }
}

void Canvas::drawSmoothArc(float cx, float cy, float outer, float inner, uint32_t startDeg, uint32_t endDeg,
                           uint16_t color, uint32_t, bool) {
  if (inner < 0.0f) inner = 0.0f;
  const float sweep = static_cast<float>(endDeg > startDeg ? endDeg - startDeg : 0);
  if (sweep <= 0.0f || outer <= inner) return;
  const bool full = sweep >= 360.0f;
  const float middle = (outer + inner) * 0.5f;
  const float half = (outer - inner) * 0.5f;
  const float toRad = static_cast<float>(PI) / 180.0f;
  // 0 degrees points down; angles grow clockwise on the screen.
  const float s0 = -sinf(startDeg * toRad), c0 = cosf(startDeg * toRad);
  const float s1 = -sinf(endDeg * toRad), c1 = cosf(endDeg * toRad);
  const float reach = outer + 0.5f;
  const int16_t y0 = max<int16_t>(clipY0_, lowest(cy - reach));
  const int16_t y1 = min<int16_t>(clipY1_ - 1, highest(cy + reach));
  const int16_t x0 = max<int16_t>(clipX0_, lowest(cx - reach));
  const int16_t x1 = min<int16_t>(clipX1_ - 1, highest(cx + reach));
  for (int16_t y = y0; y <= y1; ++y) {
    const float dy = y - cy;
    for (int16_t x = x0; x <= x1; ++x) {
      const float dx = x - cx;
      const float d2 = dx * dx + dy * dy;
      const float low = inner - 0.5f;
      if (d2 >= reach * reach || (low > 0.0f && d2 <= low * low)) continue;
      const float d = sqrtf(d2);
      float distance = fabsf(d - middle) - half;
      if (!full) {
        float angle = atan2f(-dx, dy) / toRad;
        if (angle < 0.0f) angle += 360.0f;
        float from = angle - static_cast<float>(startDeg % 360);
        if (from < 0.0f) from += 360.0f;
        if (from > sweep) {
          // Outside the sweep: rounded ends.
          const float ex0 = dx - s0 * middle, ey0 = dy - c0 * middle;
          const float ex1 = dx - s1 * middle, ey1 = dy - c1 * middle;
          distance = sqrtf(min(ex0 * ex0 + ey0 * ey0, ex1 * ex1 + ey1 * ey1)) - half;
        }
      }
      cover(x, y, color, clamp01(0.5f - distance));
    }
  }
}

void Canvas::fillTriangle(float ax, float ay, float bx, float by, float qx, float qy, uint16_t color) {
  // Signed distances to the three edges; the smallest one is the coverage.
  const float area = (bx - ax) * (qy - ay) - (by - ay) * (qx - ax);
  if (area == 0.0f) return;
  const float sign = area > 0.0f ? 1.0f : -1.0f;
  struct Edge {
    float nx, ny, c;
  } edges[3];
  const float px[4] = {ax, bx, qx, ax};
  const float py[4] = {ay, by, qy, ay};
  for (int i = 0; i < 3; ++i) {
    const float ex = px[i + 1] - px[i];
    const float ey = py[i + 1] - py[i];
    const float length = sqrtf(ex * ex + ey * ey);
    edges[i].nx = -ey / length * sign;
    edges[i].ny = ex / length * sign;
    edges[i].c = -(edges[i].nx * px[i] + edges[i].ny * py[i]);
  }
  const int16_t x0 = max<int16_t>(clipX0_, lowest(min(ax, min(bx, qx))));
  const int16_t x1 = min<int16_t>(clipX1_ - 1, highest(max(ax, max(bx, qx))));
  const int16_t y0 = max<int16_t>(clipY0_, lowest(min(ay, min(by, qy))));
  const int16_t y1 = min<int16_t>(clipY1_ - 1, highest(max(ay, max(by, qy))));
  for (int16_t y = y0; y <= y1; ++y) {
    for (int16_t x = x0; x <= x1; ++x) {
      float inside = 1.0f;
      for (const Edge& e : edges) inside = min(inside, e.nx * x + e.ny * y + e.c + 0.5f);
      cover(x, y, color, clamp01(inside));
    }
  }
}

void Canvas::blendRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color, uint8_t alpha) {
  if (!clip(x, y, w, h)) return;
  const uint32_t level = levelOf(alpha);
  if (level == 0) return;
  // The mix is linear per channel: `color` once, then one multiply per pixel.
  const uint32_t fg = spread(color);
  for (int16_t j = 0; j < h; ++j) {
    uint16_t* p = pixels_ + static_cast<int32_t>(y + j) * width_ + x;
    for (int16_t i = 0; i < w; ++i) p[i] = swap(mix(fg, swap(p[i]), level));
  }
}

void Canvas::fadeRows(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color, bool solidAtTop) {
  for (int16_t j = 0; j < h; ++j) {
    const int16_t from = solidAtTop ? h - j : j + 1;
    blendRect(x, y + j, w, 1, color, static_cast<uint8_t>(230 * from / h));
  }
}

void Canvas::mask8(const uint8_t* alpha, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  int16_t cx = x, cy = y, cw = w, ch = h;
  if (!clip(cx, cy, cw, ch)) return;
  const uint32_t fg = spread(color);
  const uint16_t solid = swap(color);
  for (int16_t j = 0; j < ch; ++j) {
    const uint8_t* a = alpha + static_cast<int32_t>(cy - y + j) * w + (cx - x);
    uint16_t* p = pixels_ + static_cast<int32_t>(cy + j) * width_ + cx;
    for (int16_t i = 0; i < cw; ++i) {
      const uint8_t v = a[i];
      if (v < 4) continue;
      p[i] = v >= 252 ? solid : swap(mix(fg, swap(p[i]), levelOf(v)));
    }
  }
}

void Canvas::mask4(const uint8_t* alpha, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  int16_t cx = x, cy = y, cw = w, ch = h;
  if (!clip(cx, cy, cw, ch)) return;
  const uint32_t fg = spread(color);
  const uint16_t solid = swap(color);
  for (int16_t j = 0; j < ch; ++j) {
    uint32_t index = static_cast<uint32_t>(cy - y + j) * w + (cx - x);
    uint16_t* p = pixels_ + static_cast<int32_t>(cy + j) * width_ + cx;
    for (int16_t i = 0; i < cw; ++i, ++index) {
      const uint8_t v = (index & 1) ? alpha[index >> 1] & 0x0F : alpha[index >> 1] >> 4;
      if (v == 0) continue;
      p[i] = v == 15 ? solid : swap(mix(fg, swap(p[i]), levelOf(v * 17)));
    }
  }
}
