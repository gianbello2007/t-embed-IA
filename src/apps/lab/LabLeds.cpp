#include "apps/HardwareLabApp.h"

#include "hardware/Rgb.h"

namespace {
const char* const kModes[] = {"Um por vez (posição)", "Vermelho", "Verde", "Azul", "Branco", "Arco-íris girando",
                              "Apagados"};
constexpr uint8_t kModeCount = sizeof(kModes) / sizeof(kModes[0]);

void hsv(uint16_t h, uint8_t out[3]) {  // h: 0..1535, full saturation and value
  const uint8_t x = h & 0xFF;
  switch (h >> 8) {
    case 0: out[0] = 255; out[1] = x; out[2] = 0; break;
    case 1: out[0] = 255 - x; out[1] = 255; out[2] = 0; break;
    case 2: out[0] = 0; out[1] = 255; out[2] = x; break;
    case 3: out[0] = 0; out[1] = 255 - x; out[2] = 255; break;
    case 4: out[0] = x; out[1] = 0; out[2] = 255; break;
    default: out[0] = 255; out[1] = 0; out[2] = 255 - x; break;
  }
}
}  // namespace

void LabLedsScreen::onEnter() {
  list_.reset(kModeCount);
  mode_ = 0;
  modeStart_ = millis();
  // The Lab drives the ring with the same override the scripts use; the
  // status colours come back when the screen closes.
  services_->rgb->beginScript();
  apply();
}

void LabLedsScreen::onExit() {
  services_->rgb->endScript();
}

bool LabLedsScreen::handle(const InputEvent& event) {
  if (list_.handle(event)) return true;
  if (event.type != InputEventType::kPrimaryClick) return false;
  mode_ = static_cast<uint8_t>(list_.selected());
  modeStart_ = millis();
  apply();
  return true;
}

void LabLedsScreen::tick() {
  if (mode_ == 0 || mode_ == 5) apply();  // animated modes
}

void LabLedsScreen::apply() {
  const uint32_t t = millis() - modeStart_;
  for (uint8_t i = 0; i < 8; ++i) {
    uint8_t* c = colors_[i];
    c[0] = c[1] = c[2] = 0;
    switch (mode_) {
      case 0:
        if (i == (t / 700) % 8) c[0] = c[1] = c[2] = 255;
        break;
      case 1: c[0] = 255; break;
      case 2: c[1] = 255; break;
      case 3: c[2] = 255; break;
      case 4: c[0] = c[1] = c[2] = 255; break;
      case 5: hsv(static_cast<uint16_t>((i * 192 + t / 3) % 1536), c); break;
      default: break;
    }
    services_->rgb->setScriptPixel(i, c[0], c[1], c[2]);
  }
}

void LabLedsScreen::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  // What the ring should show now, LED 1 to 8, left to right.
  const int16_t top = theme::kContentTop + 4;
  gfx.card(6, top, theme::kWidth - 12, 34, theme::kSurface, theme::kBorder);
  for (uint8_t i = 0; i < 8; ++i) {
    const int16_t x = 30 + i * 37;
    const int16_t y = top + 17;
    const bool lit = (colors_[i][0] | colors_[i][1] | colors_[i][2]) != 0;
    const uint16_t color = c.color565(colors_[i][0], colors_[i][1], colors_[i][2]);
    c.fillCircle(x, y, 11, lit ? color : theme::kSurfaceHigh);
    char n[4];
    snprintf(n, sizeof(n), "%u", i + 1);
    const bool light = colors_[i][0] + colors_[i][1] + colors_[i][2] > 380 || colors_[i][1] > 200;
    gfx.text(n, x, y - 7, Font::kSmall, lit && light ? TFT_BLACK : theme::kTextMuted, TC_DATUM);
  }
  list_.draw(gfx, top + 38, theme::kContentHeight - 38 - 20, [this](uint16_t i, char*, size_t) {
    ListRow row;
    row.title = kModes[i];
    if (i == mode_) row.titleColor = theme::kAccent;
    return row;
  });
  labui::hint(gfx, "os LEDs devem repetir o desenho · apertar: escolher");
}
