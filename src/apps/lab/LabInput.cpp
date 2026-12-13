#include "apps/HardwareLabApp.h"

#include "core/AppManager.h"
#include "services/Settings.h"

void LabInputScreen::onEnter() {
  position_ = 0;
  clockwise_ = counterClockwise_ = clicks_ = longPresses_ = backClicks_ = 0;
  last_ = "—";
  lastAt_ = 0;
  angle_ = 0;
}

bool LabInputScreen::handle(const InputEvent& event) {
  lastAt_ = millis();
  switch (event.type) {
    case InputEventType::kRotateClockwise:
      ++position_;
      ++clockwise_;
      last_ = "girou → horário";
      return true;
    case InputEventType::kRotateCounterClockwise:
      --position_;
      ++counterClockwise_;
      last_ = "girou ← anti-horário";
      return true;
    case InputEventType::kPrimaryClick:
      ++clicks_;
      last_ = "apertou o encoder";
      return true;
    case InputEventType::kPrimaryLongPress:
      ++longPresses_;
      last_ = "segurou o encoder";
      return true;
    case InputEventType::kBackClick:
      ++backClicks_;
      last_ = "apertou o botão voltar";
      return true;
    case InputEventType::kBackLongPress:
      services_->apps->pop();  // the only way out, so every other press can be tested
      return true;
  }
  return false;
}

bool LabInputScreen::animating() const {
  return millis() - lastAt_ < 400 || fabsf(angle_ - position_ * 0.5236f) > 0.01f;
}

void LabInputScreen::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  // Dial: one notch per detent, eased towards the current position.
  const float target = position_ * 0.5236f;  // 30 degrees per step
  angle_ += (target - angle_) * 0.35f;
  const int16_t cx = 62, cy = theme::kContentTop + 62, r = 44;
  c.fillCircle(cx, cy, r, theme::kSurface);
  c.drawCircle(cx, cy, r, theme::kBorder);
  for (int i = 0; i < 12; ++i) {
    const float a = i * 0.5236f;
    c.drawLine(cx + static_cast<int16_t>((r - 6) * sinf(a)), cy - static_cast<int16_t>((r - 6) * cosf(a)),
               cx + static_cast<int16_t>((r - 2) * sinf(a)), cy - static_cast<int16_t>((r - 2) * cosf(a)),
               theme::kTextFaint);
  }
  const int16_t px = cx + static_cast<int16_t>((r - 14) * sinf(angle_));
  const int16_t py = cy - static_cast<int16_t>((r - 14) * cosf(angle_));
  c.drawWideLine(cx, cy, px, py, 4, theme::kAccent, theme::kSurface);
  c.fillCircle(px, py, 5, theme::kAccent);
  const bool flash = millis() - lastAt_ < 250;
  c.fillCircle(cx, cy, 8, flash ? theme::kAccent : theme::kSurfaceHigh);

  char text[48];
  snprintf(text, sizeof(text), "%+ld", static_cast<long>(position_));
  gfx.text(text, cx, cy + r + 4, Font::kBold, theme::kText, TC_DATUM);

  int16_t y = theme::kContentTop + 6;
  const int16_t x = 128;
  gfx.textFit(last_, x, y, theme::kWidth - x - 8, Font::kBold, flash ? theme::kAccent : theme::kText);
  y += 22;
  auto line = [&](const char* label, uint32_t value) {
    snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(value));
    gfx.text(label, x, y, Font::kSmall, theme::kTextMuted);
    gfx.text(text, theme::kWidth - 10, y, Font::kSmall, theme::kText, TR_DATUM);
    y += 16;
  };
  line("Passos horários", clockwise_);
  line("Passos anti-horários", counterClockwise_);
  line("Cliques no encoder", clicks_);
  line("Encoder segurado", longPresses_);
  line("Botão voltar", backClicks_);
  const SettingsData& cfg = services_->settings->data();
  snprintf(text, sizeof(text), "%s · %u transições por passo", cfg.invertEncoder ? "invertido" : "normal",
           static_cast<unsigned>(cfg.encoderStep));
  gfx.textFit(text, x, y + 2, theme::kWidth - x - 8, Font::kSmall, theme::kTextFaint);
  labui::hint(gfx, "segure o botão voltar para sair");
}
