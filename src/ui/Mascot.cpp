#include "ui/Mascot.h"

#include "ui/Theme.h"

namespace {
constexpr uint32_t kBlinkEvery = 4100;
constexpr uint32_t kBlinkMs = 150;
constexpr uint32_t kGlanceEvery = 13000;  // looks to both sides
constexpr uint32_t kGlanceMs = 1500;
constexpr uint32_t kJumpMs = 340;
constexpr uint8_t kJumps = 2;
}  // namespace

void Mascot::setMood(Mood mood) {
  if (mood == mood_) return;
  play(mood);
}

bool Mascot::animating() const {
  const uint32_t t = millis() - since_;
  switch (mood_) {
    case Mood::kIdle:
      // One extra frame after each movement leaves it at rest.
      return t % kBlinkEvery < kBlinkMs + 60 || t % kGlanceEvery < kGlanceMs + 60;
    case Mood::kHappy:
      return t < kJumpMs * kJumps + 60;
    case Mood::kError:
      return t < 500;
    default:
      return true;
  }
}

void Mascot::draw(Gfx& gfx, int16_t cx, int16_t ground, uint8_t unit) {
  Canvas& c = gfx.canvas();
  const int16_t u = unit;
  const uint32_t t = millis() - since_;

  int16_t lift = 0;       // the whole body, pixels up
  int16_t sway = 0;       // sideways, pixels
  int16_t armLeft = 0;    // pixels up from the resting height
  int16_t armRight = 0;
  uint8_t legsUp = 0;     // bit per leg, left to right
  float eyeX = look_;     // -1..1
  float eyeY = 0;         // -1..1
  bool closed = false;
  bool smiling = false;
  bool crossed = false;
  const uint16_t body = theme::kAccent;  // orange in every mood: the eyes tell what happened

  switch (mood_) {
    case Mood::kIdle: {
      closed = t > kBlinkEvery && t % kBlinkEvery < kBlinkMs;
      const uint32_t glance = t % kGlanceEvery;
      if (t > kGlanceEvery && glance < kGlanceMs) {
        eyeX = glance < kGlanceMs / 2 ? -1.0f : 1.0f;
      }
      break;
    }
    case Mood::kWalking: {
      const uint8_t step = (t / 110) % 4;
      legsUp = step == 0 ? 0b0101 : step == 2 ? 0b1010 : 0;
      lift = step % 2 == 0 ? max(1, u / 4) : 0;
      eyeX = 1.0f;
      break;
    }
    case Mood::kThinking: {
      const uint8_t step = (t / 170) % 4;
      legsUp = step == 0 ? 0b0101 : step == 2 ? 0b1010 : 0;
      sway = static_cast<int16_t>(lroundf(sinf(t / 700.0f) * u * 1.2f));
      eyeX = cosf(t / 700.0f) > 0 ? 1.0f : -1.0f;
      eyeY = -1.0f;
      break;
    }
    case Mood::kListening: {
      const int16_t reach = static_cast<int16_t>(level_ * 3.4f * u);
      armLeft = reach + static_cast<int16_t>(sinf(t / 130.0f) * level_ * u);
      armRight = reach - static_cast<int16_t>(sinf(t / 130.0f) * level_ * u);
      lift = static_cast<int16_t>(level_ * u * 0.5f);
      closed = t % 3700 < kBlinkMs && t > 3700;
      break;
    }
    case Mood::kHappy: {
      smiling = true;
      const uint32_t jump = t / kJumpMs;
      if (jump < kJumps) {
        const float p = (t % kJumpMs) / static_cast<float>(kJumpMs);
        lift = static_cast<int16_t>(4.0f * p * (1.0f - p) * u * (jump == 0 ? 2.6f : 1.6f));
        armLeft = armRight = lift > 0 ? 2 * u : 0;
      }
      break;
    }
    case Mood::kError:
      crossed = true;
      if (t < 420) sway = static_cast<int16_t>(sinf(t / 28.0f) * u * 0.8f * (1.0f - t / 420.0f));
      break;
    case Mood::kSleeping:
      closed = true;
      lift = static_cast<int16_t>(lroundf(-0.5f * u * (0.5f + 0.5f * sinf(t / 900.0f))));
      break;
  }

  const int16_t x0 = cx - 9 * u + sway;
  const int16_t y0 = ground - kUnitsHigh * u - max<int16_t>(lift, 0);
  const int16_t squash = lift < 0 ? -lift : 0;  // breathing: the top comes down

  // Legs: columns 4, 6, 11 and 13, two units tall.  A lifted leg is shorter;
  // off the ground they all hang from the body.
  static const uint8_t kLegs[4] = {4, 6, 11, 13};
  for (uint8_t i = 0; i < 4; ++i) {
    const int16_t length = (legsUp & (1 << i)) ? u : 2 * u;
    c.fillRect(x0 + kLegs[i] * u, y0 + 8 * u, u, length, body);
  }
  // Body: 12 x 8.  Arms: 2 x 2 at half height.
  c.fillRect(x0 + 3 * u, y0 + squash, 12 * u, 8 * u - squash, body);
  c.fillRect(x0 + u, y0 + 4 * u - armLeft + squash / 2, 2 * u, 2 * u, body);
  c.fillRect(x0 + 15 * u, y0 + 4 * u - armRight + squash / 2, 2 * u, 2 * u, body);

  // Eyes: columns 5 and 12, one unit wide, two tall.
  const uint16_t ink = theme::kBackground;
  const int16_t shiftX = static_cast<int16_t>(lroundf(eyeX * u * 0.8f));
  const int16_t shiftY = static_cast<int16_t>(lroundf(eyeY * u * 0.7f));
  for (uint8_t side = 0; side < 2; ++side) {
    const int16_t ex = x0 + (side == 0 ? 5 : 12) * u + shiftX;
    const int16_t ey = y0 + 2 * u + shiftY + squash;
    if (closed) {
      c.fillRect(ex - u / 2, ey + u + u / 4, 2 * u, max(1, u / 2), ink);
    } else if (smiling && u >= 3) {
      // "^": two short strokes.
      const float w = max(1.6f, u * 0.55f);
      const float mx = ex + (u - 1) * 0.5f;
      c.drawWideLine(mx - u, ey + 1.7f * u, mx, ey + 0.7f * u, w, ink);
      c.drawWideLine(mx, ey + 0.7f * u, mx + u, ey + 1.7f * u, w, ink);
    } else if (crossed && u >= 3) {
      const float w = max(1.4f, u * 0.45f);
      const float mx = ex + (u - 1) * 0.5f;
      const float my = ey + u - 0.5f;
      const float r = u * 0.7f;
      c.drawWideLine(mx - r, my - r, mx + r, my + r, w, ink);
      c.drawWideLine(mx + r, my - r, mx - r, my + r, w, ink);
    } else {
      c.fillRect(ex, ey, u, 2 * u, ink);
    }
  }

  if (mood_ == Mood::kThinking) {
    gfx.spark(x0 + 17.2f * u, y0 - 0.6f * u, max(4.0f, 1.7f * u), theme::kText);
  } else if (mood_ == Mood::kSleeping && u >= 3) {
    // A "z" drifts up from the head.
    const float p = (t % 2400) / 2400.0f;
    const uint16_t color = Canvas::alphaBlend(static_cast<uint8_t>(220 * (1.0f - p)), theme::kTextMuted,
                                              theme::kBackground);
    gfx.text("z", x0 + 16 * u + static_cast<int16_t>(p * 2 * u), y0 - static_cast<int16_t>(p * 3 * u) - 6,
             Font::kSmall, color);
  }
}

void Mascot::scene(Gfx& gfx, const char* title, const char* detail) {
  constexpr int16_t cx = theme::kWidth / 2;
  draw(gfx, cx, theme::kContentTop + 58, 4);
  gfx.textFit(title, cx, theme::kContentTop + 68, theme::kWidth - 24, Font::kTitle, theme::kText, TC_DATUM);
  if (detail != nullptr) {
    gfx.textBlock(detail, cx, theme::kContentTop + 96, theme::kWidth - 40, Font::kSmall, theme::kTextMuted, 2,
                  TC_DATUM);
  }
}
