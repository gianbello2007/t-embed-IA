#include "apps/HardwareLabApp.h"

#include "core/AppManager.h"
#include "hardware/Display.h"
#include "services/Settings.h"

namespace {
const char* const kMenu[] = {"Cores sólidas", "Gradientes", "Pixels e bordas", "Orientação", "Brilho",
                             "Movimento e FPS"};
constexpr uint8_t kMenuCount = sizeof(kMenu) / sizeof(kMenu[0]);

struct Solid {
  const char* name;
  uint8_t r, g, b;
};
const Solid kSolids[] = {{"Vermelho", 255, 0, 0},   {"Verde", 0, 255, 0},     {"Azul", 0, 0, 255},
                         {"Branco", 255, 255, 255}, {"Preto", 0, 0, 0},       {"Cinza 50%", 128, 128, 128},
                         {"Ciano", 0, 255, 255},    {"Magenta", 255, 0, 255}, {"Amarelo", 255, 255, 0}};
constexpr uint8_t kSolidCount = sizeof(kSolids) / sizeof(kSolids[0]);

uint16_t hue(TFT_eSprite& c, uint16_t h) {  // h: 0..1535
  const uint8_t x = h & 0xFF;
  switch (h >> 8) {
    case 0: return c.color565(255, x, 0);
    case 1: return c.color565(255 - x, 255, 0);
    case 2: return c.color565(0, 255, x);
    case 3: return c.color565(0, 255 - x, 255);
    case 4: return c.color565(x, 0, 255);
    default: return c.color565(255, 0, 255 - x);
  }
}

void label(Gfx& gfx, const char* text, bool dark) {
  const uint16_t fg = dark ? TFT_BLACK : TFT_WHITE;
  gfx.text(text, theme::kWidth - 6, theme::kHeight - 16, Font::kSmall, fg, TR_DATUM);
}
}  // namespace

void LabDisplayScreen::onEnter() {
  list_.reset(kMenuCount);
  mode_ = Mode::kMenu;
}

void LabDisplayScreen::onExit() {
  leaveMode();
}

void LabDisplayScreen::leaveMode() {
  if (mode_ == Mode::kBrightness) services_->display->setBacklight(services_->settings->data().brightness);
  mode_ = Mode::kMenu;
}

bool LabDisplayScreen::handle(const InputEvent& event) {
  const bool cw = event.type == InputEventType::kRotateClockwise;
  const bool ccw = event.type == InputEventType::kRotateCounterClockwise;
  if (mode_ == Mode::kMenu) {
    if (list_.handle(event)) return true;
    if (event.type != InputEventType::kPrimaryClick) return false;
    mode_ = static_cast<Mode>(list_.selected() + 1);
    variant_ = 0;
    if (mode_ == Mode::kBrightness) level_ = services_->display->backlight();
    if (mode_ == Mode::kMotion) {
      motionStart_ = millis();
      fpsWindowStart_ = millis();
      fpsFrames_ = 0;
      fps_ = 0;
    }
    return true;
  }
  if (event.type == InputEventType::kPrimaryClick || event.type == InputEventType::kBackClick) {
    leaveMode();
    return true;
  }
  if (event.type == InputEventType::kBackLongPress) {
    leaveMode();
    return false;  // AppManager goes home
  }
  if (!cw && !ccw) return true;
  if (mode_ == Mode::kBrightness) {
    level_ = static_cast<uint8_t>(constrain(static_cast<int>(level_) + (cw ? 1 : -1), 1, 16));
    services_->display->setBacklight(level_);
    return true;
  }
  const uint8_t variants = mode_ == Mode::kColors ? kSolidCount : mode_ == Mode::kGradients ? 2
                           : mode_ == Mode::kPixels                                       ? 4
                                                                                          : 1;
  variant_ = static_cast<uint8_t>((variant_ + (cw ? 1 : variants - 1)) % variants);
  return true;
}

bool LabDisplayScreen::animating() const {
  return mode_ == Mode::kMotion || (mode_ == Mode::kMenu && list_.animating());
}

void LabDisplayScreen::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  const int16_t W = theme::kWidth, H = theme::kHeight;
  switch (mode_) {
    case Mode::kMenu: {
      list_.draw(gfx, theme::kContentTop + 2, theme::kContentHeight - 18, [](uint16_t i, char*, size_t) {
        ListRow r;
        r.title = kMenu[i];
        r.chevron = true;
        return r;
      });
      labui::hint(gfx, "apertar: abrir · girar: trocar padrão · voltar: menu");
      return;
    }
    case Mode::kColors: {
      const Solid& s = kSolids[variant_];
      c.fillSprite(c.color565(s.r, s.g, s.b));
      char text[48];
      snprintf(text, sizeof(text), "%s  %u/%u", s.name, variant_ + 1, kSolidCount);
      label(gfx, text, s.r + s.g + s.b > 380);
      return;
    }
    case Mode::kGradients: {
      if (variant_ == 0) {
        const int16_t band = H / 4;
        for (int16_t x = 0; x < W; ++x) {
          const uint8_t v = static_cast<uint8_t>(x * 255 / (W - 1));
          c.drawFastVLine(x, 0, band, c.color565(v, 0, 0));
          c.drawFastVLine(x, band, band, c.color565(0, v, 0));
          c.drawFastVLine(x, band * 2, band, c.color565(0, 0, v));
          c.drawFastVLine(x, band * 3, H - band * 3, c.color565(v, v, v));
        }
        label(gfx, "R G B e cinza: sem faixas bruscas", false);
      } else {
        for (int16_t x = 0; x < W; ++x) c.drawFastVLine(x, 0, H, hue(c, static_cast<uint16_t>(x * 1535L / (W - 1))));
        label(gfx, "Arco-íris", true);
      }
      return;
    }
    case Mode::kPixels: {
      c.fillSprite(TFT_BLACK);
      if (variant_ == 0) {
        for (int16_t y = 0; y < H; ++y)
          for (int16_t x = (y & 1); x < W; x += 2) c.drawPixel(x, y, TFT_WHITE);
        label(gfx, "Xadrez de 1 pixel", false);
      } else if (variant_ == 1) {
        for (int16_t y = 0; y < H; y += 2) c.drawFastHLine(0, y, W, TFT_WHITE);
        label(gfx, "Linhas horizontais", false);
      } else if (variant_ == 2) {
        for (int16_t x = 0; x < W; x += 2) c.drawFastVLine(x, 0, H, TFT_WHITE);
        label(gfx, "Linhas verticais", false);
      } else {
        for (int16_t x = 0; x < W; x += 20) c.drawFastVLine(x, 0, H, theme::kBorder);
        for (int16_t y = 0; y < H; y += 20) c.drawFastHLine(0, y, W, theme::kBorder);
        c.drawRect(0, 0, W, H, TFT_RED);
        c.drawRect(1, 1, W - 2, H - 2, TFT_GREEN);
        gfx.text("A borda vermelha deve aparecer inteira", W / 2, H / 2 - 10, Font::kSmall, TFT_WHITE, TC_DATUM);
      }
      return;
    }
    case Mode::kOrientation: {
      c.fillSprite(theme::kBackground);
      c.fillTriangle(0, 0, 26, 0, 0, 26, theme::kAccent);
      c.fillTriangle(W - 1, 0, W - 27, 0, W - 1, 26, theme::kGood);
      c.fillTriangle(0, H - 1, 26, H - 1, 0, H - 27, theme::kInfo);
      c.fillTriangle(W - 1, H - 1, W - 27, H - 1, W - 1, H - 27, theme::kWarning);
      gfx.text("0,0", 30, 4, Font::kSmall, theme::kAccent);
      gfx.text("319,0", W - 30, 4, Font::kSmall, theme::kGood, TR_DATUM);
      gfx.text("0,169", 30, H - 16, Font::kSmall, theme::kInfo);
      gfx.text("319,169", W - 30, H - 16, Font::kSmall, theme::kWarning, TR_DATUM);
      gfx.text("Texto na horizontal e legível", W / 2, H / 2 - 22, Font::kBody, theme::kText, TC_DATUM);
      gfx.text("cores dos cantos: coral, verde, azul, amarelo", W / 2, H / 2 + 2, Font::kSmall, theme::kTextMuted,
               TC_DATUM);
      return;
    }
    case Mode::kBrightness: {
      c.fillSprite(theme::kBackground);
      char text[16];
      snprintf(text, sizeof(text), "%u / 16", level_);
      gfx.text("Brilho do backlight (AW9364)", W / 2, 22, Font::kBody, theme::kTextMuted, TC_DATUM);
      gfx.text(text, W / 2, 56, Font::kClock, theme::kText, TC_DATUM);
      gfx.progress(30, 118, W - 60, 10, level_ / 16.0f, theme::kAccent, theme::kSurfaceHigh);
      labui::hint(gfx, "girar: ajustar · apertar: voltar (restaura o brilho das Configurações)");
      return;
    }
    case Mode::kMotion: {
      const uint32_t now = millis();
      const uint32_t t = now - motionStart_;
      c.fillSprite(TFT_BLACK);
      for (int i = 0; i < 8; ++i) {
        const int16_t x = static_cast<int16_t>((t / 4 + i * 40) % (W + 40)) - 40;
        c.fillRect(x, 0, 20, H, hue(c, static_cast<uint16_t>(i * 192)));
      }
      const float phase = t / 600.0f;
      const int16_t bx = static_cast<int16_t>(W / 2 + (W / 2 - 20) * sinf(phase));
      const int16_t by = static_cast<int16_t>(H / 2 + (H / 2 - 20) * sinf(phase * 1.7f));
      c.fillCircle(bx, by, 14, TFT_WHITE);
      ++fpsFrames_;
      if (now - fpsWindowStart_ >= 1000) {
        fps_ = fpsFrames_ * 1000.0f / (now - fpsWindowStart_);
        fpsFrames_ = 0;
        fpsWindowStart_ = now;
      }
      c.fillRoundRect(6, 6, 150, 22, 6, TFT_BLACK);
      char text[40];
      snprintf(text, sizeof(text), "%.0f quadros/s", fps_);
      gfx.text(text, 14, 9, Font::kSmall, TFT_WHITE);
      return;
    }
  }
}
