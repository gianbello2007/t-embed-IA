#include "apps/HidTypeApp.h"

#include "apps/UsbUi.h"
#include "core/AppManager.h"

namespace {
constexpr uint32_t kCountdownMs = 3000;
constexpr int16_t kBoxTop = theme::kContentTop + 4;
constexpr int16_t kBoxHeight = 62;
}  // namespace

void HidTypeApp::open(const char* text, size_t length, const char* source) {
  text_.assign(text, length);
  snprintf(source_, sizeof(source_), "%s", source != nullptr ? source : "texto");
}

void HidTypeApp::onEnter() {
  phase_ = Phase::kPreview;
  status_ = UsbService::TypeStatus();
  prefsChanged_ = false;
  sheet_.close();
  prepare();
}

void HidTypeApp::onExit() {
  // Never keep typing behind another screen.
  if (usb_->typing()) usb_->cancelTyping();
  if (prefsChanged_) usb_->savePrefs();
  sheet_.close();
  PVector<hid::Stroke>().swap(strokes_);
  PString().swap(text_);
}

void HidTypeApp::prepare() {
  strokes_.clear();
  conversion_ = usb_->prepare(text_.data(), text_.size(), strokes_);
  // Count the breaks that remain after the final ones are dropped.
  size_t end = text_.size();
  while (end > 0 && (text_[end - 1] == '\n' || text_[end - 1] == '\r')) --end;
  breaks_ = 0;
  for (size_t i = 0; i < end; ++i) {
    if (text_[i] == '\n') ++breaks_;
  }
  invalidate();
}

uint32_t HidTypeApp::estimatedSeconds(size_t strokes) const {
  const uint16_t rate = UsbService::kSpeeds[usb_->prefs().speed];
  return static_cast<uint32_t>((strokes + rate - 1) / rate);
}

void HidTypeApp::openActions() {
  const UsbService::Prefs& p = usb_->prefs();
  char detail[28];
  sheet_.open("Digitar no computador");
  if (!usb_->active()) {
    sheet_.add(kActivate, Icon::kUsb, "Ativar modo USB", "console volta ao reiniciar", theme::kAccent);
  } else if (!strokes_.empty()) {
    snprintf(detail, sizeof(detail), "começa em 3 s");
    sheet_.add(kTypeNow, Icon::kPlay, "Digitar agora", detail, theme::kAccent);
  }
  sheet_.add(kLayout, Icon::kKeyboard, "Layout do computador", hid::shortName(p.layout));
  snprintf(detail, sizeof(detail), "%s (%u/s)", UsbService::speedLabel(p.speed), UsbService::kSpeeds[p.speed]);
  sheet_.add(kSpeed, Icon::kSettings, "Velocidade", detail);
  sheet_.add(kNewline, Icon::kChevronRight, "Quebra de linha", UsbService::newlineLabel(p.newline));
  sheet_.add(kTabs, Icon::kCode, "Tabulação", p.tabsAsSpaces ? "4 espaços" : "tecla Tab");
  sheet_.add(kIndent, Icon::kEditor, "Recuo no início da linha", p.stripIndent ? "remover" : "manter");
  sheet_.add(kClose, Icon::kCross, "Fechar sem digitar");
  invalidate();
}

void HidTypeApp::runAction(int action) {
  UsbService::Prefs& p = usb_->prefs();
  switch (action) {
    case kTypeNow:
      startCountdown();
      return;
    case kActivate:
      if (usbui::activate(*services_, *usb_)) openActions();
      return;
    case kLayout:
      p.layout = static_cast<hid::Layout>((static_cast<uint8_t>(p.layout) + 1) % hid::kLayoutCount);
      break;
    case kSpeed:
      p.speed = static_cast<uint8_t>((p.speed + 1) % UsbService::kSpeedCount);
      break;
    case kNewline:
      p.newline = static_cast<UsbService::Newline>((static_cast<uint8_t>(p.newline) + 1) % 3);
      break;
    case kTabs:
      p.tabsAsSpaces = !p.tabsAsSpaces;
      break;
    case kIndent:
      p.stripIndent = !p.stripIndent;
      break;
    case kClose:
      services_->apps->pop();
      return;
    default:
      return;
  }
  prefsChanged_ = true;
  prepare();
  openActions();  // keep the menu open while adjusting
}

void HidTypeApp::startCountdown() {
  if (!usb_->active() || strokes_.empty()) return;
  if (!usb_->mounted()) {
    services_->apps->toast("Conecte o cabo ao computador", theme::kWarning);
    return;
  }
  phase_ = Phase::kCountdown;
  countdownStart_ = millis();
  invalidate();
}

bool HidTypeApp::handle(const InputEvent& event) {
  if (sheet_.isOpen()) {
    const int choice = sheet_.handle(event);
    if (choice >= 0) runAction(choice);
    invalidate();
    return true;
  }
  switch (phase_) {
    case Phase::kPreview:
      if (event.type == InputEventType::kPrimaryClick || event.type == InputEventType::kPrimaryLongPress) {
        openActions();
        return true;
      }
      return false;  // back closes
    case Phase::kCountdown:
      // Any key stops the countdown: nothing has been typed.
      phase_ = Phase::kPreview;
      services_->apps->toast("Cancelado antes de digitar", theme::kTextMuted);
      invalidate();
      return true;
    case Phase::kTyping:
      switch (event.type) {
        case InputEventType::kPrimaryClick:
          usb_->setPaused(status_.state != UsbService::TypeState::kPaused);
          return true;
        case InputEventType::kRotateClockwise:
        case InputEventType::kRotateCounterClockwise: {
          UsbService::Prefs& p = usb_->prefs();
          const bool faster = event.type == InputEventType::kRotateClockwise;
          if (faster && p.speed + 1 < UsbService::kSpeedCount) ++p.speed;
          if (!faster && p.speed > 0) --p.speed;
          prefsChanged_ = true;
          invalidate();
          return true;
        }
        default:  // button or long press: stop now
          usb_->cancelTyping();
          return true;
      }
    case Phase::kFinished:
      if (event.type == InputEventType::kPrimaryLongPress && usb_->active()) {
        phase_ = Phase::kPreview;
        prepare();
        return true;
      }
      if (event.type == InputEventType::kPrimaryClick || event.type == InputEventType::kBackClick) {
        services_->apps->pop();
        return true;
      }
      return true;
  }
  return false;
}

void HidTypeApp::tick() {
  if (phase_ == Phase::kCountdown) {
    if (millis() - countdownStart_ >= kCountdownMs) {
      if (usb_->startTyping(strokes_)) {
        phase_ = Phase::kTyping;
      } else {
        phase_ = Phase::kPreview;
        services_->apps->toast("O teclado USB está ocupado", theme::kWarning);
        prepare();
      }
    }
    invalidate();
    return;
  }
  if (phase_ == Phase::kTyping) {
    status_ = usb_->typeStatus();
    if (status_.state == UsbService::TypeState::kDone || status_.state == UsbService::TypeState::kCancelled) {
      phase_ = Phase::kFinished;
    }
    invalidate();
  }
}

bool HidTypeApp::animating() const {
  return phase_ == Phase::kCountdown || phase_ == Phase::kTyping || sheet_.animating();
}

// ------------------------------------------------------------------ drawing

void HidTypeApp::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  switch (phase_) {
    case Phase::kPreview: drawPreview(gfx); break;
    case Phase::kCountdown: drawCountdown(gfx); break;
    case Phase::kTyping: drawTyping(gfx); break;
    case Phase::kFinished: drawFinished(gfx); break;
  }
  sheet_.draw(gfx);
}

void HidTypeApp::drawPreview(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  const UsbService::Prefs& p = usb_->prefs();
  // The text as it will be typed (first lines).
  gfx.card(6, kBoxTop, theme::kWidth - 12, kBoxHeight, theme::kCodeBackground, theme::kBorder, 6);
  const int16_t rowHeight = gfx.height(Font::kMono);
  int16_t y = kBoxTop + 3;
  size_t start = 0;
  const size_t length = text_.size();
  for (int line = 0; line < 4 && start < length; ++line) {
    size_t end = start;
    while (end < length && text_[end] != '\n') ++end;
    PString shown(text_.data() + start, end - start);
    for (char& ch : shown) {
      if (ch == '\t') ch = ' ';
      if (ch == '\r') ch = ' ';
    }
    gfx.textFit(shown.c_str(), 12, y, theme::kWidth - 24, Font::kMono, theme::kText);
    y += rowHeight;
    start = end + 1;
  }
  if (length == 0) gfx.text("(texto vazio)", 12, y, Font::kSmall, theme::kTextFaint);
  gfx.text(source_, theme::kWidth - 12, kBoxTop + kBoxHeight - 14, Font::kSmall, theme::kTextFaint, TR_DATUM);

  // Facts and warnings.
  char line[96];
  y = kBoxTop + kBoxHeight + 4;
  snprintf(line, sizeof(line), "%u caracteres · %u linha%s · %s · %s · ~%lu s",
           static_cast<unsigned>(conversion_.characters), static_cast<unsigned>(breaks_ + 1), breaks_ == 0 ? "" : "s",
           hid::shortName(p.layout), UsbService::speedLabel(p.speed),
           static_cast<unsigned long>(estimatedSeconds(strokes_.size())));
  gfx.textFit(line, 8, y, theme::kWidth - 16, Font::kSmall, theme::kTextMuted);
  y += 15;

  uint16_t color = theme::kTextMuted;
  const char* link = usbui::linkLabel(*usb_, color);
  gfx.textFit(link, 8, y, theme::kWidth - 16, Font::kSmall, color);
  y += 15;
  if (usb_->active() && usb_->capsLock()) {
    gfx.textFit("Caps Lock está ligado no computador: as letras sairão trocadas", 8, y, theme::kWidth - 16,
                Font::kSmall, theme::kWarning);
    y += 15;
  }
  if (conversion_.unsupported > 0) {
    snprintf(line, sizeof(line), "%u caractere%s sem tecla no layout %s (pulados): %s",
             static_cast<unsigned>(conversion_.unsupported), conversion_.unsupported == 1 ? "" : "s",
             hid::shortName(p.layout), conversion_.sample.c_str());
    gfx.textFit(line, 8, y, theme::kWidth - 16, Font::kSmall, theme::kWarning);
    y += 15;
  }
  if (breaks_ > 0 && p.newline == UsbService::Newline::kEnter && y < theme::kHeight - 14) {
    snprintf(line, sizeof(line), "%u quebra%s viram Enter: num terminal, cada linha é executada",
             static_cast<unsigned>(breaks_), breaks_ == 1 ? "" : "s");
    gfx.textFit(line, 8, y, theme::kWidth - 16, Font::kSmall, theme::kWarning);
    y += 15;
  }
  if (y < theme::kHeight - 14) {
    gfx.text("clique: opções e Digitar agora · botão: voltar", theme::kWidth / 2, theme::kHeight - 14, Font::kSmall,
             theme::kTextFaint, TC_DATUM);
  }
  (void)c;
}

void HidTypeApp::drawCountdown(Gfx& gfx) {
  const uint32_t elapsed = millis() - countdownStart_;
  const uint32_t left = elapsed >= kCountdownMs ? 0 : (kCountdownMs - elapsed + 999) / 1000;
  char number[4];
  snprintf(number, sizeof(number), "%lu", static_cast<unsigned long>(left));
  const int16_t cy = theme::kContentTop + 46;
  gfx.canvas().fillCircle(theme::kWidth / 2, cy, 30, theme::kAccentDim);
  gfx.text(number, theme::kWidth / 2, cy - gfx.height(Font::kClock) / 2, Font::kClock, theme::kAccent, TC_DATUM);
  gfx.text("Clique na janela do computador onde o texto vai entrar", theme::kWidth / 2, cy + 40, Font::kSmall,
           theme::kText, TC_DATUM);
  gfx.text("qualquer tecla da placa cancela", theme::kWidth / 2, cy + 58, Font::kSmall, theme::kTextFaint, TC_DATUM);
  const float progress = static_cast<float>(elapsed) / kCountdownMs;
  gfx.progress(60, theme::kHeight - 14, theme::kWidth - 120, 4, progress, theme::kAccent, theme::kSurfaceHigh);
}

void HidTypeApp::drawTyping(Gfx& gfx) {
  const UsbService::Prefs& p = usb_->prefs();
  const float progress = status_.total > 0 ? static_cast<float>(status_.done) / status_.total : 0.0f;
  const char* state = "Digitando…";
  uint16_t color = theme::kAccent;
  if (status_.state == UsbService::TypeState::kPaused) {
    state = "Pausado";
    color = theme::kWarning;
  } else if (status_.state == UsbService::TypeState::kWaitingHost) {
    state = "Aguardando o computador (cabo ou repouso)";
    color = theme::kWarning;
  }
  gfx.icon(Icon::kKeyboard, 26, theme::kContentTop + 26, 22, color, theme::kBackground);
  gfx.textFit(state, 46, theme::kContentTop + 12, theme::kWidth - 56, Font::kBold, theme::kText);
  gfx.textFit(source_, 46, theme::kContentTop + 32, theme::kWidth - 56, Font::kSmall, theme::kTextMuted);
  gfx.progress(12, theme::kContentTop + 62, theme::kWidth - 24, 10, progress, color, theme::kSurfaceHigh);
  char line[80];
  const size_t left = status_.total > status_.done ? status_.total - status_.done : 0;
  snprintf(line, sizeof(line), "%u de %u teclas · %.0f%% · faltam ~%lu s", static_cast<unsigned>(status_.done),
           static_cast<unsigned>(status_.total), progress * 100.0f, static_cast<unsigned long>(estimatedSeconds(left)));
  gfx.text(line, 12, theme::kContentTop + 80, Font::kSmall, theme::kText);
  snprintf(line, sizeof(line), "Velocidade: %s (%u teclas/s) · layout %s", UsbService::speedLabel(p.speed),
           UsbService::kSpeeds[p.speed], hid::shortName(p.layout));
  gfx.text(line, 12, theme::kContentTop + 98, Font::kSmall, theme::kTextMuted);
  gfx.text(status_.state == UsbService::TypeState::kPaused ? "clique: continuar · girar: velocidade · botão: cancelar"
                                                            : "clique: pausar · girar: velocidade · botão: cancelar",
           theme::kWidth / 2, theme::kHeight - 14, Font::kSmall, theme::kTextFaint, TC_DATUM);
}

void HidTypeApp::drawFinished(Gfx& gfx) {
  const bool done = status_.state == UsbService::TypeState::kDone;
  const int16_t cy = theme::kContentTop + 40;
  gfx.icon(done ? Icon::kCheck : Icon::kCross, theme::kWidth / 2, cy, 30, done ? theme::kGood : theme::kWarning,
           theme::kBackground);
  char line[80];
  if (done) {
    snprintf(line, sizeof(line), "Pronto: %u teclas digitadas", static_cast<unsigned>(status_.total));
  } else {
    snprintf(line, sizeof(line), "Cancelado em %u de %u teclas", static_cast<unsigned>(status_.done),
             static_cast<unsigned>(status_.total));
  }
  gfx.text(line, theme::kWidth / 2, cy + 28, Font::kBold, theme::kText, TC_DATUM);
  gfx.text("Nenhum Enter final foi enviado", theme::kWidth / 2, cy + 50, Font::kSmall, theme::kTextMuted, TC_DATUM);
  gfx.text("clique: fechar · segurar: digitar de novo", theme::kWidth / 2, theme::kHeight - 14, Font::kSmall,
           theme::kTextFaint, TC_DATUM);
}
