#include "apps/PhoneApp.h"

#include "core/AppManager.h"

using State = phone::PhoneService::State;

void PhoneApp::onEnter() {
  problem_[0] = '\0';
  shown_ = services_->phone->state();
  services_->phone->allowPairing(true);
}

void PhoneApp::onExit() {
  services_->phone->allowPairing(false);
  menu_.close();
}

bool PhoneApp::handle(const InputEvent& event) {
  if (menu_.isOpen()) {
    const int item = menu_.handle(event);
    if (item > 0) choose(item);
    return true;
  }
  if (event.type == InputEventType::kPrimaryClick) {
    if (services_->phone->state() != State::kOff) {
      openMenu();
      return true;
    }
    const char* why = "";
    if (services_->phone->turnOn(why)) {
      problem_[0] = '\0';
      services_->phone->allowPairing(true);
    } else {
      snprintf(problem_, sizeof(problem_), "%s", why);
    }
    invalidate();
    return true;
  }
  if (event.type == InputEventType::kPrimaryLongPress) {
    if (services_->phone->state() != State::kOff) openMenu();
    return true;
  }
  return false;
}

void PhoneApp::openMenu() {
  menu_.open("Celular");
  menu_.add(kTurnOff, Icon::kPower, "Desligar o Bluetooth");
  const uint8_t phones = services_->phone->phones();
  char count[28];
  snprintf(count, sizeof(count), "%u pareado(s)", phones);
  if (phones > 0) menu_.add(kForget, Icon::kTrash, "Esquecer os celulares", count);
  invalidate();
}

void PhoneApp::choose(int item) {
  switch (item) {
    case kTurnOff:
      services_->phone->turnOff();
      break;
    case kForget:
      menu_.open("Esquecer? Será preciso parear de novo");
      menu_.add(kNothing, Icon::kCross, "Cancelar");
      menu_.add(kConfirmForget, Icon::kTrash, "Esquecer", nullptr, theme::kError);
      break;
    case kConfirmForget:
      services_->phone->forgetPhones();
      services_->apps->toast("Celulares esquecidos", theme::kGood);
      break;
    default:
      break;
  }
  invalidate();
}

void PhoneApp::tick() {
  phone::PhoneService& link = *services_->phone;
  const State now = link.state();
  phone::PhoneService::Moving moving;
  const bool busy = link.moving(moving);
  const bool fast = link.onWifi();
  if (now != shown_ || busy != moving_ || fast != fast_ || (busy && millis() - drawnAt_ >= 200)) {
    shown_ = now;
    moving_ = busy;
    fast_ = fast;
    drawnAt_ = millis();
    invalidate();
  }
}

bool PhoneApp::animating() const { return menu_.animating() || (!moving_ && mascot_.animating()); }

void PhoneApp::drawCode(Gfx& gfx, uint32_t code) {
  constexpr int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  gfx.text("Digite no celular", cx, top + 14, Font::kTitle, theme::kText, TC_DATUM);
  char digits[8];
  snprintf(digits, sizeof(digits), "%06lu", static_cast<unsigned long>(code));
  constexpr int16_t kBox = 36;
  constexpr int16_t kGap = 6;
  constexpr int16_t kMiddle = 10;  // between the two groups of three
  int16_t x = cx - (6 * kBox + 5 * kGap + kMiddle) / 2;
  const int16_t y = top + 50;
  for (int i = 0; i < 6; ++i) {
    gfx.card(x, y, kBox, 48, theme::kSurface, theme::kBorder);
    const char digit[2] = {digits[i], '\0'};
    gfx.text(digit, x + kBox / 2, y + (48 - gfx.height(Font::kDisplay)) / 2, Font::kDisplay, theme::kAccent, TC_DATUM);
    x += kBox + kGap + (i == 2 ? kMiddle : 0);
  }
  gfx.hint("botão: cancelar");
}

void PhoneApp::drawConnected(Gfx& gfx) {
  phone::PhoneService& link = *services_->phone;
  char name[48];
  link.phoneName(name, sizeof(name));
  phone::PhoneService::Moving moving;
  if (!link.moving(moving)) {
    mascot_.setMood(Mascot::Mood::kHappy);
    mascot_.scene(gfx, name, link.watched() ? "Mostrando esta tela no celular" : "Conectado ao app T-Embed");
    gfx.hint("clique: opções · botão: voltar");
    return;
  }
  const int16_t top = theme::kContentTop;
  gfx.headerCard(top + 6, moving.toPhone ? Icon::kPhone : Icon::kSd, moving.name,
                 moving.toPhone ? "indo para o celular" : "chegando do celular");
  const float part = moving.size > 0 ? moving.done / static_cast<float>(moving.size) : 1.0f;
  char line[64];
  snprintf(line, sizeof(line), "%d%%", static_cast<int>(part * 100));
  gfx.text(line, theme::kWidth / 2, top + 54, Font::kDisplay, theme::kText, TC_DATUM);
  gfx.progress(theme::kPadding, top + 98, theme::kWidth - 2 * theme::kPadding, 8, part, theme::kAccent,
               theme::kSurfaceHigh);
  snprintf(line, sizeof(line), "%s · %lu de %lu KB · %lu KB/s", link.onWifi() ? "Wi-Fi" : "Bluetooth",
           static_cast<unsigned long>(moving.done / 1024), static_cast<unsigned long>((moving.size + 1023) / 1024),
           static_cast<unsigned long>(moving.bytesPerSecond / 1024));
  gfx.textFit(line, theme::kWidth / 2, top + 111, theme::kWidth - 24, Font::kSmall, theme::kTextMuted, TC_DATUM);
  gfx.hint("cancele pelo celular · botão: voltar");
}

void PhoneApp::draw(Gfx& gfx) {
  gfx.canvas().fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  switch (services_->phone->state()) {
    case State::kOff:
      mascot_.setMood(problem_[0] != '\0' ? Mascot::Mood::kError : Mascot::Mood::kSleeping);
      if (problem_[0] != '\0') {
        mascot_.scene(gfx, "O Bluetooth não ligou", problem_);
      } else {
        mascot_.scene(gfx, "Conectar ao celular", "Tela, controle, teclado e arquivos no app T-Embed para Android.");
      }
      gfx.hint("clique: ligar o Bluetooth · botão: voltar");
      break;
    case State::kWaiting:
      mascot_.setMood(Mascot::Mood::kIdle);
      mascot_.scene(gfx, "Abra o app T-Embed", services_->phone->phones() > 0
                                                  ? "O seu celular conecta sozinho. Outro pode parear agora."
                                                  : "No celular, toque em Conectar. O código aparece aqui.");
      gfx.hint("clique: opções · botão: voltar");
      break;
    case State::kPairing:
      drawCode(gfx, services_->phone->code());
      break;
    case State::kConnected:
      drawConnected(gfx);
      break;
  }
  menu_.draw(gfx);
}
