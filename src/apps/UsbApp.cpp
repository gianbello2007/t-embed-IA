#include "apps/UsbApp.h"

#include "apps/UsbUi.h"
#include "core/AppManager.h"
#include "services/FileOps.h"

namespace {
constexpr int16_t kHeaderHeight = 40;

struct Shortcut {
  const char* label;
  uint8_t modifiers;
  uint8_t key;
};
// Single keys and common shortcuts, sent only when chosen.  Letters sit on the
// same keys in ABNT2, US and US-International, so these work in all three.
constexpr Shortcut kShortcuts[] = {
    {"Enter", 0, hid::kKeyEnter},
    {"Tab", 0, hid::kKeyTab},
    {"Esc", 0, hid::kKeyEscape},
    {"Backspace", 0, hid::kKeyBackspace},
    {"Delete", 0, hid::kKeyDelete},
    {"Seta para cima", 0, hid::kKeyUp},
    {"Seta para baixo", 0, hid::kKeyDown},
    {"Seta para a esquerda", 0, hid::kKeyLeft},
    {"Seta para a direita", 0, hid::kKeyRight},
    {"Ctrl+C (copiar)", hid::kCtrl, 0x06},
    {"Ctrl+V (colar)", hid::kCtrl, 0x19},
    {"Ctrl+X (recortar)", hid::kCtrl, 0x1B},
    {"Ctrl+Z (desfazer)", hid::kCtrl, 0x1D},
    {"Ctrl+A (selecionar tudo)", hid::kCtrl, 0x04},
    {"Ctrl+S (salvar)", hid::kCtrl, 0x16},
    {"Alt+Tab (trocar janela)", hid::kAlt, hid::kKeyTab},
};
constexpr uint8_t kShortcutCount = sizeof(kShortcuts) / sizeof(kShortcuts[0]);
}  // namespace

void UsbApp::begin(UsbService& usb) {
  usb_ = &usb;
  typeApp_.begin(usb);
  sendApp_.begin(usb);
}

const char* UsbApp::title() const {
  return page_ == Page::kReceiver ? "Programa receptor" : "USB";
}

void UsbApp::onEnter() {
  page_ = Page::kMain;
  prefsChanged_ = false;
  sheet_.close();
  rebuild();
  list_.reset(rowCount_);
}

void UsbApp::onResume() {
  rebuild();
  list_.setCount(rowCount_);
  invalidate();
}

void UsbApp::onExit() {
  if (prefsChanged_) usb_->savePrefs();
  prefsChanged_ = false;
  sheet_.close();
}

void UsbApp::rebuild() {
  rowCount_ = 0;
  if (!usb_->active()) rows_[rowCount_++] = kActivate;
  rows_[rowCount_++] = kTypeText;
  rows_[rowCount_++] = kTypeFile;
  rows_[rowCount_++] = kKeys;
  rows_[rowCount_++] = kSendFile;
  rows_[rowCount_++] = kLayout;
  rows_[rowCount_++] = kSpeed;
  rows_[rowCount_++] = kNewline;
  rows_[rowCount_++] = kTabs;
  rows_[rowCount_++] = kIndent;
  rows_[rowCount_++] = kReceiver;
  if (usb_->active()) rows_[rowCount_++] = kConsole;
  lastActive_ = usb_->active();
}

// ------------------------------------------------------------------ entry points

void UsbApp::typeText(const char* text, size_t length, const char* source) {
  if (length > kMaxTypeBytes) {
    services_->apps->toast("Texto grande demais para digitar (máx. 64 KB)", theme::kWarning);
    return;
  }
  typeApp_.open(text, length, source);
  services_->apps->push(&typeApp_);
}

bool UsbApp::typeFile(const char* path) {
  DirEntry entry;
  if (!services_->files->stat(path, entry) || entry.directory) {
    services_->apps->toast("Arquivo não encontrado", theme::kError);
    return false;
  }
  if (entry.size > kMaxTypeBytes) {
    services_->apps->toast("Arquivo grande demais para digitar (máx. 64 KB): use Enviar", theme::kWarning, 2600);
    return false;
  }
  PString text;
  if (!services_->files->readText(path, text, kMaxTypeBytes)) {
    services_->apps->toast("Erro ao ler o arquivo", theme::kError);
    return false;
  }
  if (memchr(text.data(), '\0', text.size()) != nullptr) {
    services_->apps->toast("Arquivo binário: use Enviar ao computador", theme::kWarning, 2400);
    return false;
  }
  typeText(text.data(), text.size(), paths::base(path));
  return true;
}

void UsbApp::sendFile(const char* path) {
  DirEntry entry;
  if (!services_->files->stat(path, entry) || entry.directory) {
    services_->apps->toast("Escolha um arquivo (pastas não são enviadas)", theme::kWarning);
    return;
  }
  sendApp_.open(path, entry.size);
  services_->apps->push(&sendApp_);
}

// ------------------------------------------------------------------ input

void UsbApp::openKeys() {
  if (!usb_->active()) {
    services_->apps->toast("Ative o modo USB primeiro", theme::kWarning);
    return;
  }
  sheet_.open("Enviar tecla ao computador");
  for (uint8_t i = 0; i < kShortcutCount; ++i) {
    sheet_.add(kKeyBase + i, Icon::kKeyboard, kShortcuts[i].label);
  }
  invalidate();
}

void UsbApp::activateRow(Row row) {
  UsbService::Prefs& p = usb_->prefs();
  switch (row) {
    case kActivate:
      if (usbui::activate(*services_, *usb_)) {
        rebuild();
        list_.reset(rowCount_);
      }
      break;
    case kTypeText: {
      Keyboard::Options options;
      options.prompt = "Texto para digitar no computador";
      options.multiline = true;
      options.maxBytes = 2000;
      options.okLabel = "Revisar";
      keyboard_.open(options, [this](bool accepted, const String& text) {
        if (accepted && text.length() > 0) typeText(text.c_str(), text.length(), "texto digitado na placa");
      });
      services_->apps->push(&keyboard_);
      break;
    }
    case kTypeFile:
      picker_.open("Arquivo para digitar", "/T-EMBED-AI", nullptr, [this](const PString& path, uint32_t) {
        typeFile(path.c_str());
      });
      services_->apps->push(&picker_);
      break;
    case kKeys:
      openKeys();
      break;
    case kSendFile:
      picker_.open("Arquivo para enviar", "/T-EMBED-AI", nullptr, [this](const PString& path, uint32_t) {
        sendFile(path.c_str());
      });
      services_->apps->push(&picker_);
      break;
    case kLayout:
      sheet_.open("Layout do teclado do computador");
      for (uint8_t i = 0; i < hid::kLayoutCount; ++i) {
        const hid::Layout layout = static_cast<hid::Layout>(i);
        sheet_.add(kLayoutBase + i, Icon::kKeyboard, hid::name(layout), layout == p.layout ? "atual" : nullptr,
                   layout == p.layout ? theme::kAccent : 0);
      }
      break;
    case kSpeed:
      p.speed = static_cast<uint8_t>((p.speed + 1) % UsbService::kSpeedCount);
      prefsChanged_ = true;
      break;
    case kNewline:
      p.newline = static_cast<UsbService::Newline>((static_cast<uint8_t>(p.newline) + 1) % 3);
      prefsChanged_ = true;
      break;
    case kTabs:
      p.tabsAsSpaces = !p.tabsAsSpaces;
      prefsChanged_ = true;
      break;
    case kIndent:
      p.stripIndent = !p.stripIndent;
      prefsChanged_ = true;
      break;
    case kReceiver:
      page_ = Page::kReceiver;
      break;
    case kConsole:
      sheet_.open("Voltar ao modo console?");
      sheet_.add(kConfirmConsole, Icon::kSystem, "Reiniciar no modo console", "console e Web Flasher",
                 theme::kAccent);
      sheet_.add(0, Icon::kCross, "Continuar no modo USB");
      break;
  }
  invalidate();
}

bool UsbApp::handle(const InputEvent& event) {
  if (sheet_.isOpen()) {
    const int choice = sheet_.handle(event);
    if (choice == kConfirmConsole) {
      if (prefsChanged_) usb_->savePrefs();
      usb_->restartToConsole();
    } else if (choice >= kKeyBase && choice < kKeyBase + kShortcutCount) {
      const Shortcut& shortcut = kShortcuts[choice - kKeyBase];
      if (usb_->tapKey(shortcut.modifiers, shortcut.key)) {
        services_->apps->toast(shortcut.label, theme::kGood, 900);
      } else {
        services_->apps->toast(usb_->mounted() ? "Teclado ocupado" : "Computador não conectado", theme::kWarning);
      }
      openKeys();  // stays open for the next key
    } else if (choice >= kLayoutBase && choice < kLayoutBase + hid::kLayoutCount) {
      usb_->prefs().layout = static_cast<hid::Layout>(choice - kLayoutBase);
      prefsChanged_ = true;
    }
    invalidate();
    return true;
  }
  if (page_ == Page::kReceiver) {
    if (event.type == InputEventType::kBackClick || event.type == InputEventType::kPrimaryClick) {
      page_ = Page::kMain;
      invalidate();
      return true;
    }
    return event.type != InputEventType::kBackLongPress;
  }
  if (list_.handle(event)) {
    invalidate();
    return true;
  }
  if (event.type == InputEventType::kPrimaryClick && list_.selected() < rowCount_) {
    activateRow(rows_[list_.selected()]);
    return true;
  }
  return false;
}

void UsbApp::tick() {
  const bool active = usb_->active();
  const bool mounted = usb_->mounted();
  const bool receiver = usb_->receiverConnected();
  const bool caps = usb_->capsLock();
  if (active != lastActive_) {
    rebuild();
    list_.setCount(rowCount_);
  }
  if (active != lastActive_ || mounted != lastMounted_ || receiver != lastReceiver_ || caps != lastCaps_) {
    lastMounted_ = mounted;
    lastReceiver_ = receiver;
    lastCaps_ = caps;
    invalidate();
  }
}

bool UsbApp::animating() const {
  return list_.animating() || sheet_.animating();
}

// ------------------------------------------------------------------ drawing

ListRow UsbApp::row(uint16_t index, char* s, size_t n) {
  ListRow r;
  const UsbService::Prefs& p = usb_->prefs();
  r.hasIcon = true;
  switch (rows_[index]) {
    case kActivate:
      r.title = "Ativar modo USB";
      r.icon = Icon::kUsb;
      r.titleColor = theme::kAccent;
      snprintf(s, n, "teclado + dados");
      break;
    case kTypeText:
      r.title = "Digitar texto…";
      r.icon = Icon::kKeyboard;
      r.chevron = true;
      break;
    case kTypeFile:
      r.title = "Digitar arquivo…";
      r.icon = Icon::kEditor;
      r.chevron = true;
      break;
    case kKeys:
      r.title = "Teclas e atalhos";
      r.icon = Icon::kKeyboard;
      r.chevron = true;
      break;
    case kSendFile:
      r.title = "Enviar arquivo ao computador…";
      r.icon = Icon::kSend;
      r.chevron = true;
      break;
    case kLayout:
      r.title = "Layout do computador";
      r.icon = Icon::kSettings;
      snprintf(s, n, "%s", hid::shortName(p.layout));
      break;
    case kSpeed:
      r.title = "Velocidade";
      r.icon = Icon::kSettings;
      snprintf(s, n, "%s (%u/s)", UsbService::speedLabel(p.speed), UsbService::kSpeeds[p.speed]);
      break;
    case kNewline:
      r.title = "Quebra de linha";
      r.icon = Icon::kChevronRight;
      snprintf(s, n, "%s", UsbService::newlineLabel(p.newline));
      break;
    case kTabs:
      r.title = "Tabulação";
      r.icon = Icon::kCode;
      snprintf(s, n, "%s", p.tabsAsSpaces ? "4 espaços" : "tecla Tab");
      break;
    case kIndent:
      r.title = "Recuo no início da linha";
      r.icon = Icon::kEditor;
      snprintf(s, n, "%s", p.stripIndent ? "remover" : "manter");
      break;
    case kReceiver:
      r.title = "Programa receptor";
      r.icon = Icon::kInfo;
      r.chevron = true;
      snprintf(s, n, "%s", usb_->receiverConnected() ? "conectado" : "como usar");
      r.detailColor = usb_->receiverConnected() ? theme::kGood : 0;
      break;
    case kConsole:
      r.title = "Voltar ao modo console";
      r.icon = Icon::kSystem;
      snprintf(s, n, "reinicia");
      break;
  }
  if (s[0] != '\0') r.detail = s;
  return r;
}

void UsbApp::drawHeader(Gfx& gfx) {
  const int16_t y = theme::kContentTop + 4;
  gfx.card(6, y, theme::kWidth - 12, kHeaderHeight - 6, theme::kSurface, theme::kBorder);
  uint16_t color = theme::kTextMuted;
  const char* link = usbui::linkLabel(*usb_, color);
  gfx.icon(Icon::kUsb, 24, y + 17, 18, usb_->active() ? color : theme::kTextMuted, theme::kSurface);
  gfx.text(usb_->active() ? "Modo USB" : "Modo console", 40, y + 3, Font::kBold, theme::kText);
  gfx.textFit(link, 40, y + 19, theme::kWidth - 130, Font::kSmall, color);
  int16_t x = theme::kWidth - 14;
  if (usb_->active() && usb_->capsLock()) {
    const int16_t w = gfx.textWidth("CAPS", Font::kSmall) + 12;
    gfx.pill(x - w, y + 9, w, 16, theme::kWarning);
    gfx.text("CAPS", x - w / 2, y + 10, Font::kSmall, theme::kAccentInk, TC_DATUM);
    x -= w + 6;
  }
  if (usb_->receiverConnected()) {
    const int16_t w = gfx.textWidth("receptor", Font::kSmall) + 12;
    gfx.pill(x - w, y + 9, w, 16, theme::kGood);
    gfx.text("receptor", x - w / 2, y + 10, Font::kSmall, theme::kAccentInk, TC_DATUM);
  }
}

void UsbApp::drawReceiver(Gfx& gfx) {
  int16_t y = theme::kContentTop + 6;
  gfx.text("Para receber arquivos no computador:", 10, y, Font::kBold, theme::kText);
  y += 22;
  const char* const kSteps[] = {
      "1. Instale o Python 3 e rode:  pip install pyserial",
      "2. Baixe tembed_receiver.py na página do Web Flasher",
      "   (ou na pasta tools/ do projeto no GitHub)",
      "3. Rode:  python tembed_receiver.py --pasta Recebidos",
      "4. Na placa: Enviar arquivo ao computador",
  };
  for (const char* step : kSteps) {
    gfx.textFit(step, 10, y, theme::kWidth - 20, Font::kSmall, theme::kTextMuted);
    y += 16;
  }
  y += 2;
  gfx.textFit("Sem o receptor aberto, nada é gravado no computador. Ele nunca sobrescreve: cria \"nome (2)\".", 10,
              y, theme::kWidth - 20, Font::kSmall, theme::kTextFaint);
  uint16_t color = theme::kTextMuted;
  const char* state = usb_->receiverConnected() ? "Receptor conectado agora" : usbui::linkLabel(*usb_, color);
  if (usb_->receiverConnected()) color = theme::kGood;
  gfx.textFit(state, 10, theme::kHeight - 16, theme::kWidth - 20, Font::kSmall, color);
}

void UsbApp::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  if (page_ == Page::kReceiver) {
    drawReceiver(gfx);
    return;
  }
  drawHeader(gfx);
  list_.draw(gfx, theme::kContentTop + kHeaderHeight, theme::kContentHeight - kHeaderHeight,
             [this](uint16_t i, char* s, size_t n) {
               s[0] = '\0';
               return row(i, s, n);
             });
  sheet_.draw(gfx);
}
