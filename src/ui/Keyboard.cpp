#include "ui/Keyboard.h"

#include "core/AppManager.h"
#include "services/Settings.h"

// Word list of the smart keyboard, put in flash by the build (platformio.ini).
extern const uint8_t kWordList[] asm("_binary_data_words_pt_bin_start");
extern const uint8_t kWordListEnd[] asm("_binary_data_words_pt_bin_end");

namespace {
constexpr int16_t kFieldTop = 24;

// Smart shape.
constexpr int16_t kFieldTall = 44;
constexpr int16_t kTopY = 73;
constexpr int16_t kTopH = 30;
constexpr int16_t kTopW = 22;
constexpr int16_t kTopLeft = 162;       // letters inside a word; the words end before it
constexpr int16_t kTopStartLeft = 6;    // the 14 letters between words
constexpr int16_t kFixedY = 109;
constexpr int16_t kFixedH = 19;
constexpr int16_t kFixedW = 15;
constexpr int16_t kFixedLeft = 3;
constexpr uint8_t kFixedColumns = 21;
constexpr int16_t kLineH = 20;
constexpr int16_t kTextLeft = 18;
constexpr int16_t kTextWidth = theme::kWidth - 38;

// Grid shape: tabs, digits, three rows of keys, functions.
constexpr int16_t kFieldShort = 23;
constexpr int16_t kTabsTop = 49;
constexpr int16_t kGridTop = 67;
constexpr int16_t kKeyPitch = 17;
constexpr int16_t kKeyH = 15;
constexpr int16_t kKeyW = 31;
constexpr int16_t kGridLeft = 5;
constexpr uint8_t kColumns = 10;
constexpr uint8_t kDigitKeys = kColumns;
constexpr uint8_t kCharKeys = kColumns * 3;
constexpr uint8_t kFnStart = kDigitKeys + kCharKeys;
constexpr uint8_t kRowTabs = 0;
constexpr uint8_t kRowDigits = 1;
constexpr uint8_t kRowMiddle = 3;
constexpr uint8_t kRowFn = 5;
constexpr uint8_t kRows = 6;

struct Category {
  const char* tab;
  const char* keys[kCharKeys];   // UTF-8 labels (typed as-is)
  const char* upper[kCharKeys];  // with shift, or nullptr for same
};

// clang-format off
const Category kCategories[] = {
  {"abc",
   {"q","w","e","r","t","y","u","i","o","p",
    "a","s","d","f","g","h","j","k","l","\xC3\xA7",
    "z","x","c","v","b","n","m",",",".","?"},
   {"Q","W","E","R","T","Y","U","I","O","P",
    "A","S","D","F","G","H","J","K","L","\xC3\x87",
    "Z","X","C","V","B","N","M",";",":","!"}},
  {"\xC3\xA0\xC3\xA9",
   {"\xC3\xA1","\xC3\xA0","\xC3\xA2","\xC3\xA3","\xC3\xA9","\xC3\xAA","\xC3\xAD","\xC3\xB3","\xC3\xB4","\xC3\xB5",
    "\xC3\xBA","\xC3\xBC","\xC3\xA7","\xC3\xB1","\xC3\xA8","\xC3\xAC","\xC3\xB2","\xC3\xB9","\xC3\xA4","\xC3\xB6",
    "\xC2\xAA","\xC2\xBA","\xC2\xB0","\xC2\xAB","\xC2\xBB","\xC2\xBF","\xC2\xA1","\xE2\x80\x9C","\xE2\x80\x9D","\xE2\x80\xA6"},
   {"\xC3\x81","\xC3\x80","\xC3\x82","\xC3\x83","\xC3\x89","\xC3\x8A","\xC3\x8D","\xC3\x93","\xC3\x94","\xC3\x95",
    "\xC3\x9A","\xC3\x9C","\xC3\x87","\xC3\x91","\xC3\x88","\xC3\x8C","\xC3\x92","\xC3\x99","\xC3\x84","\xC3\x96",
    "\xC2\xAA","\xC2\xBA","\xC2\xB0","\xC2\xAB","\xC2\xBB","\xC2\xBF","\xC2\xA1","\xE2\x80\x98","\xE2\x80\x99","\xE2\x80\x94"}},
  {"123",
   {"!","\"","$","'","_","\\","`",";",":","?",
    "+","-","*","/","=","%","(",")","[","]",
    "{","}","<",">","^","&","|","~","#","@"},
   {"!","\"","$","'","_","\\","`",";",":","?",
    "\xC2\xB1","\xC3\x97","\xC3\xB7","\xE2\x82\xAC","\xE2\x89\xA0","\xE2\x80\xB0","\xC2\xB2","\xC2\xB3","\xC2\xBD","\xC2\xBC",
    "\xC2\xA7","\xC2\xA3","\xC2\xA5","\xC2\xA2","\xC2\xA9","\xC2\xAE","\xE2\x84\xA2","\xE2\x80\xA2","\xC2\xB7","\xC2\xB6"}},
  {"</>",
   {";",":","\"","'","`","\\","/","!","?","_",
    "&&","||","==","!=","<=",">=","->","=>","::","//",
    "()","[]","{}","<>","/*","*/","#","$","@","++"},
   {nullptr}},
  {"mat",
   {"\xE2\x88\xAB","\xE2\x88\xAC","\xE2\x88\xAE","\xE2\x88\x91","\xE2\x88\x8F","\xE2\x88\x9E","\xE2\x88\x9A","\xE2\x88\x9B","\xE2\x88\x82","\xE2\x88\x87",
    "\xCF\x80","\xCE\x94","\xCE\xB8","\xCF\x83","\xCE\xBB","\xCE\xBC","\xCE\xB1","\xCE\xB2","\xCE\xB3","\xCE\xB5",
    "\xE2\x89\xA4","\xE2\x89\xA5","\xE2\x89\xA0","\xE2\x89\x88","\xC2\xB1","\xC3\x97","\xC3\xB7","\xE2\x86\x92","\xE2\x88\x88","\xE2\x88\x80"},
   {"\xE2\x88\x83","\xE2\x84\x9D","\xE2\x84\x95","\xE2\x84\xA4","\xE2\x84\x9A","\xE2\x84\x82","\xE2\x88\x85","\xE2\x88\xAA","\xE2\x88\xA9","\xE2\x8A\x82",
    "\xCE\xA3","\xCE\xA0","\xCE\xA9","\xCF\x89","\xCF\x86","\xCF\x88","\xCF\x81","\xCF\x84","\xCE\xB7","\xCE\xBE",
    "\xC2\xB2","\xC2\xB3","\xE2\x81\xBF","\xE2\x82\x80","\xE2\x82\x81","\xE2\x82\x82","\xC2\xB7","\xE2\x87\x92","\xE2\x87\x94","\xC2\xB0"}},
  {"TeX",
   {"\\int","\\iint","\\lim","\\sum","\\prod","\\sqrt{}","\\frac{}{}","\\infty","\\partial","\\nabla",
    "\\alpha","\\beta","\\theta","\\pi","\\sigma","\\Delta","\\lambda","\\mu","\\cdot","\\times",
    "^{}","_{}","\\le","\\ge","\\neq","\\to","\\vec{}","\\pm","\\matrix","$$"},
   {nullptr}},
};
// clang-format on
constexpr uint8_t kCategoryCount = sizeof(kCategories) / sizeof(kCategories[0]);

const char* const kDigits[kDigitKeys] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"};
const char* const kMatrix = "\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}";

const WordPredictor& predictor() {
  static WordPredictor shared;
  static bool tried = false;
  if (!tried) {
    tried = true;
    if (!shared.begin(kWordList, static_cast<size_t>(kWordListEnd - kWordList))) {
      Serial.println("Teclado: lista de palavras ausente; sem previsao");
    }
  }
  return shared;
}
}  // namespace

void Keyboard::open(const Options& options, Done done) {
  options_ = options;
  prompt_ = options.prompt;  // the caller's text may not outlive this call
  options_.prompt = "";
  options_.initial = String();
  done_ = std::move(done);
  entry_.begin(&predictor(), options.password ? Kind::kCode : options.kind,
               std::string(options.initial.c_str(), options.initial.length()), options.maxBytes);
  finished_ = false;
  movingCursor_ = false;
  symbolsOnce_ = false;
  category_ = 0;
  menu_.close();
  lastStep_ = millis();
  grid_ = gridOnly();
}

void Keyboard::onEnter() {
  useGrid(gridOnly() || services_->settings->data().gridKeyboard);
  const Rect r = highlightTarget();
  highlightX_ = r.x;
  highlightY_ = r.y;
  highlightW_ = r.w;
  highlightH_ = r.h;
}

void Keyboard::onExit() {
  // Do not keep what was typed in RAM longer than needed.
  entry_.wipe();
}

void Keyboard::insertText(const char* text, bool done) {
  if (finished_) return;
  if (text[0] != '\0') {
    std::string clean(text);
    for (size_t i = 0; i < clean.size(); ++i) {
      if (clean[i] == '\n' && options_.multiline) continue;
      if (static_cast<uint8_t>(clean[i]) < 0x20) clean[i] = ' ';
    }
    menu_.close();
    const bool fits = entry_.insert(clean.c_str());
    if (!grid_) selected_ = entry_.ringStart();
    textChanged(fits);
    std::fill(clean.begin(), clean.end(), '\0');  // it may be a password
    if (!fits) return;
  }
  if (done) finish(true);
}

void Keyboard::finish(bool accepted) {
  if (finished_) return;
  finished_ = true;
  Done done = done_;
  const String text(entry_.finished().c_str());
  services_->apps->pop();
  if (done) done(accepted, text);
}

void Keyboard::useGrid(bool grid) {
  grid_ = grid;
  symbolsOnce_ = false;
  if (grid_) {
    category_ = 0;
    startGrid();
  }
  layoutText();
}

// After every change of the text or of the cursor.
void Keyboard::textChanged(bool fits) {
  if (fits) {
    lastTyped_ = millis();
  } else {
    services_->apps->toast("Limite de texto atingido", theme::kWarning);
  }
  layoutText();
}

void Keyboard::erase() {
  lastDelete_ = millis();
  entry_.backspace();
  layoutText();
}

// ------------------------------------------------------------------ menu

void Keyboard::openMenu() {
  menu_.open();
  menu_.add(kMenuOk, options_.multiline ? Icon::kSend : Icon::kCheck, options_.okLabel);
  if (grid_ && !gridOnly()) {
    menu_.add(kMenuLetters, Icon::kKeyboard, "Voltar às letras");
  } else if (!grid_) {
    menu_.add(kMenuSymbols, Icon::kKeyboard, "Acentos e símbolos");
  }
  menu_.add(kMenuShift, Icon::kUpload, "Maiúsculas",
            entry_.locked() ? "travadas" : entry_.upper() ? "próxima letra" : "não");
  if (options_.multiline) menu_.add(kMenuNewline, Icon::kPlus, "Nova linha");
  if (!entry_.text().empty()) {
    menu_.add(kMenuCursor, Icon::kSliders, "Mover o cursor");
    menu_.add(kMenuDeleteWord, Icon::kTrash, "Apagar a palavra");
  }
  if (!gridOnly()) {
    menu_.add(kMenuShape, Icon::kDial, "Jeito de escrever",
              services_->settings->data().gridKeyboard ? "grade" : "previsão");
  }
  menu_.add(kMenuCancel, Icon::kCross, "Sair sem salvar");
}

void Keyboard::choose(int item) {
  switch (item) {
    case kMenuOk:
      finish(true);
      return;
    case kMenuSymbols:
      useGrid(true);
      symbolsOnce_ = true;
      category_ = 1;
      row_ = kRowTabs;
      return;
    case kMenuLetters:
      if (services_->settings->data().gridKeyboard) {
        category_ = 0;
        startGrid();
      } else {
        useGrid(false);
      }
      return;
    case kMenuShift:
      entry_.pressShift();
      layoutText();
      return;
    case kMenuNewline:
      textChanged(entry_.insert("\n"));
      return;
    case kMenuCursor:
      movingCursor_ = true;
      return;
    case kMenuDeleteWord:
      entry_.deleteWord();
      textChanged(true);
      return;
    case kMenuShape: {
      SettingsData& cfg = services_->settings->data();
      cfg.gridKeyboard = !cfg.gridKeyboard;
      services_->settings->save();
      useGrid(cfg.gridKeyboard);
      return;
    }
    case kMenuCancel:
      finish(false);
      return;
  }
}

// ----------------------------------------------------------------- input

bool Keyboard::handle(const InputEvent& event) {
  const int choice = menu_.handle(event);
  if (choice >= 0) choose(choice);
  if (choice != Sheet::kIgnored) return true;

  const bool forward = event.type == InputEventType::kRotateClockwise;
  if (forward || event.type == InputEventType::kRotateCounterClockwise) {
    const uint32_t gap = event.atMillis - lastRotate_;
    lastRotate_ = event.atMillis;
    if (movingCursor_) {
      for (uint8_t i = 0; i < (gap < 40 ? 4 : 1); ++i) entry_.moveCursor(forward ? 1 : -1);
      layoutText();
    } else if (grid_) {
      rotateGrid(forward, gap);
    } else {
      rotateSmart(forward, gap);
    }
    return true;
  }
  if (movingCursor_ && event.type != InputEventType::kBackLongPress) {
    movingCursor_ = false;
    return true;
  }
  switch (event.type) {
    case InputEventType::kPrimaryClick:
      if (grid_) {
        clickGrid();
      } else {
        const SmartEntry::Item item = entry_.ringItem(selected_);
        textChanged(item.word ? entry_.acceptWord(item.index) : entry_.typeKey(item.key));
      }
      return true;
    case InputEventType::kPrimaryLongPress:
      openMenu();
      return true;
    case InputEventType::kBackClick:
      if (symbolsOnce_) {
        useGrid(false);
      } else if (entry_.text().empty() && millis() - lastDelete_ > 700) {
        finish(false);  // on an empty field it leaves, unless it was still erasing
      } else {
        erase();
      }
      return true;
    case InputEventType::kBackLongPress:
      finish(false);
      return true;
    default:
      return false;
  }
}

bool Keyboard::animating() const {
  const Rect r = highlightTarget();
  return menu_.animating() || fabsf(highlightX_ - r.x) > 0.5f || fabsf(highlightY_ - r.y) > 0.5f ||
         fabsf(highlightW_ - r.w) > 0.5f || fabsf(highlightH_ - r.h) > 0.5f || millis() - lastTyped_ < 600;
}

// ----------------------------------------------------------- smart shape

void Keyboard::rotateSmart(bool forward, uint32_t gap) {
  const uint8_t size = entry_.ringSize();
  if (size == 0) return;
  // One key per step, always, where the likely ones are; a fast spin crosses
  // the fixed keys quicker.
  const SmartEntry::Item from = entry_.ringItem(selected_);
  uint8_t steps = gap < 45 && !from.word && from.index != SmartEntry::kNoKey ? 3 : 1;
  while (steps-- > 0) {
    selected_ = forward ? (selected_ + 1) % size : (selected_ + size - 1) % size;
    const SmartEntry::Item item = entry_.ringItem(selected_);
    if (item.word || item.index == SmartEntry::kNoKey) break;
  }
}

Keyboard::Rect Keyboard::ringRect(uint8_t position) const {
  const SmartEntry::Item item = entry_.ringItem(position);
  if (item.word) return {wordX_[item.index], kTopY, wordW_[item.index], kTopH};
  if (item.index == SmartEntry::kNoKey) {
    const int16_t left = entry_.wordStart() ? kTopStartLeft : kTopLeft;
    return {static_cast<int16_t>(left + position * kTopW), kTopY, kTopW - 2, kTopH};
  }
  return {static_cast<int16_t>(kFixedLeft + item.index % kFixedColumns * kFixedW),
          static_cast<int16_t>(kFixedY + item.index / kFixedColumns * (kFixedH + 1)), kFixedW - 1, kFixedH};
}

// Words that fit to the left of the letters, and the two lines of text around
// the cursor.  The knob goes back to the start.
void Keyboard::layoutText() {
  if (grid_) return;
  Gfx& gfx = *services_->gfx;
  int16_t right = kTopLeft - 4;
  uint8_t fit = 0;
  for (; fit < entry_.wordCount(); ++fit) {
    const int16_t w = gfx.textWidth(entry_.word(fit), Font::kBody) + 12;
    if (right - w < 4 && fit > 0) break;
    wordX_[fit] = max<int16_t>(4, right - w);
    wordW_[fit] = right - wordX_[fit];
    right = wordX_[fit] - 3;
  }
  entry_.limitWords(fit);
  selected_ = entry_.ringStart();

  const std::string& text = entry_.text();
  lineStart_[0] = lineEnd_[0] = lineStart_[1] = lineEnd_[1] = 0;
  cursorLine_ = 0;
  uint8_t line = 0;    // of the pair being filled
  bool found = false;  // the cursor's line is in the pair
  size_t start = 0;
  while (true) {
    int16_t width = 0;
    size_t i = start, lastSpace = 0;
    bool full = false;
    while (i < text.size() && text[i] != '\n') {
      const size_t from = i;
      width += gfx.advance(Font::kBody, utf8::decode(text.data(), text.size(), i));
      if (text[from] == ' ') {
        lastSpace = i;  // a space may hang over the edge
      } else if (width > kTextWidth) {
        i = lastSpace > start ? lastSpace : from;
        full = true;
        break;
      }
    }
    if (line == 2) {
      lineStart_[0] = lineStart_[1];
      lineEnd_[0] = lineEnd_[1];
      line = 1;
    }
    lineStart_[line] = start;
    lineEnd_[line] = i;
    // A cursor on the break belongs to the next line.
    if (!found && entry_.cursor() >= start && (entry_.cursor() < i || (entry_.cursor() == i && !full))) {
      found = true;
      cursorLine_ = line;
    }
    ++line;
    if (i >= text.size() && !full) break;
    if (found && line == 2) break;
    start = full ? i : i + 1;
  }
}

void Keyboard::drawSmart(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  const std::string& text = entry_.text();

  gfx.card(8, kFieldTop, theme::kWidth - 16, kFieldTall, theme::kSurface, theme::kSurface, 10);
  if (text.empty()) gfx.textFit(prompt_.c_str(), kTextLeft + 4, kFieldTop + 2, kTextWidth, Font::kBody, theme::kTextFaint);
  for (uint8_t i = 0; i < 2; ++i) {
    const int16_t y = kFieldTop + 2 + i * kLineH;
    gfx.textN(text.data() + lineStart_[i], lineEnd_[i] - lineStart_[i], kTextLeft, y, Font::kBody, theme::kText);
    if (i == cursorLine_ && (movingCursor_ || (millis() / 500) % 2 == 0)) {
      const int16_t x = kTextLeft + gfx.measure(text.data() + lineStart_[i], entry_.cursor() - lineStart_[i], Font::kBody);
      c.fillRect(min<int16_t>(x, theme::kWidth - 14), y + 2, 2, 17, theme::kAccent);
    }
  }

  if (movingCursor_) {
    gfx.icon(Icon::kSliders, theme::kWidth / 2, kTopY + 22, 24, theme::kAccent);
    gfx.text("Gire para mover o cursor", theme::kWidth / 2, kTopY + 42, Font::kBody, theme::kTextMuted, TC_DATUM);
    gfx.hint("clique: pronto");
    return;
  }

  const uint8_t size = entry_.ringSize();
  for (uint8_t i = 0; i < size; ++i) {
    const SmartEntry::Item item = entry_.ringItem(i);
    if (!item.word && item.index != SmartEntry::kNoKey) continue;
    const Rect r = ringRect(i);
    c.fillSmoothRoundRect(r.x, r.y, r.w, r.h, 7, item.word ? theme::kAccentDim : theme::kSurface);
  }
  moveHighlight(millis());
  c.fillSmoothRoundRect(highlightX_, highlightY_, highlightW_, highlightH_, highlightH_ > 24 ? 7 : 5, theme::kAccent);

  const bool upper = entry_.upper();
  const auto label = [upper](char key, char* out) {
    if (key == ' ') {
      strcpy(out, "\xE2\x90\xA3");  // ␣
      return;
    }
    out[0] = upper && key >= 'a' && key <= 'z' ? static_cast<char>(key - 32) : key;
    out[1] = '\0';
  };
  char s[4];
  for (uint8_t i = 0; i < size; ++i) {
    const SmartEntry::Item item = entry_.ringItem(i);
    if (!item.word && item.index != SmartEntry::kNoKey) continue;
    const Rect r = ringRect(i);
    const uint16_t ink = i == selected_ ? theme::kAccentInk : theme::kText;
    if (item.word) {
      gfx.textFit(entry_.word(item.index), r.x + r.w / 2, r.y + 5, r.w - 6, Font::kBody, ink, TC_DATUM);
    } else {
      label(item.key, s);
      gfx.text(s, r.x + r.w / 2, r.y + 5, Font::kBold, ink, TC_DATUM);
    }
  }
  // The fixed keys: the ones already on top are dimmed, the knob skips them.
  const SmartEntry::Item chosen = entry_.ringItem(selected_);
  for (uint8_t i = 0; i < SmartEntry::kFixedCount; ++i) {
    const char key = SmartEntry::kFixed[i];
    label(key, s);
    const bool isSelected = !chosen.word && chosen.index == i;
    gfx.text(s, kFixedLeft + i % kFixedColumns * kFixedW + (kFixedW - 1) / 2,
             kFixedY - 1 + i / kFixedColumns * (kFixedH + 1), Font::kBody,
             isSelected ? theme::kAccentInk : entry_.onTop(key) ? theme::kBorder : theme::kTextMuted, TC_DATUM);
  }

  // Holding opens the menu, with sending as its first item.
  char hint[96];
  snprintf(hint, sizeof(hint), text.empty() ? "clique: digitar · segure: menu · botão: sair"
                               : chosen.word ? "clique: usar a palavra · segure: %s…"
                                             : "clique: digitar · segure: %s… · botão: apagar",
           options_.okLabel);
  gfx.hint(hint);
}

// ------------------------------------------------------------ grid shape

void Keyboard::startGrid() {
  stage_ = Stage::kRow;
  row_ = options_.digits ? kRowDigits : kRowMiddle;
  selected_ = kDigitKeys;
}

uint8_t Keyboard::keyCount() const {
  return kFnStart + (options_.multiline ? 7 : 6);
}

uint8_t Keyboard::rowOf(uint8_t key) const {
  return key >= kFnStart ? kRowFn : kRowDigits + key / kColumns;
}

Keyboard::Key Keyboard::keyAt(uint8_t index) const {
  if (index < kDigitKeys) return {kDigits[index], nullptr, Fn::kNone};
  if (index < kFnStart) {
    const Category& category = kCategories[category_];
    const uint8_t at = index - kDigitKeys;
    const char* label = category.keys[at];
    if (entry_.upper() && category.upper[0] != nullptr && category.upper[at] != nullptr) label = category.upper[at];
    if (category_ == 5 && at == 28) return {"\\matrix", kMatrix, Fn::kNone};
    return {label, nullptr, Fn::kNone};
  }
  static const Key kSingle[] = {{"\xE2\x87\xA7", nullptr, Fn::kShift},
                                {"espa\xC3\xA7o", " ", Fn::kSpace},
                                {"\xE2\x8C\xAB", nullptr, Fn::kBackspace},
                                {"\xE2\x86\x90", nullptr, Fn::kLeft},
                                {"\xE2\x86\x92", nullptr, Fn::kRight},
                                {"OK", nullptr, Fn::kOk}};
  static const Key kMulti[] = {{"\xE2\x87\xA7", nullptr, Fn::kShift},
                               {"espa\xC3\xA7o", " ", Fn::kSpace},
                               {"\xE2\x8C\xAB", nullptr, Fn::kBackspace},
                               {"\xE2\x86\x90", nullptr, Fn::kLeft},
                               {"\xE2\x86\x92", nullptr, Fn::kRight},
                               {"\xE2\x86\xB5", "\n", Fn::kNewline},
                               {"OK", nullptr, Fn::kOk}};
  Key key = options_.multiline ? kMulti[index - kFnStart] : kSingle[index - kFnStart];
  if (key.fn == Fn::kOk) key.label = options_.okLabel;
  return key;
}

Keyboard::Rect Keyboard::keyRect(uint8_t index) const {
  if (index < kFnStart) {
    return {static_cast<int16_t>(kGridLeft + index % kColumns * kKeyW),
            static_cast<int16_t>(kGridTop + index / kColumns * kKeyPitch), kKeyW - 2, kKeyH};
  }
  // Function row: widths proportional to their role.
  static const uint8_t kSingleW[] = {34, 88, 38, 32, 32, 70};
  static const uint8_t kMultiW[] = {32, 70, 36, 30, 30, 32, 62};
  const uint8_t* widths = options_.multiline ? kMultiW : kSingleW;
  const uint8_t fn = index - kFnStart;
  int16_t x = kGridLeft;
  for (uint8_t i = 0; i < fn; ++i) x += widths[i] + 2;
  return {x, static_cast<int16_t>(kGridTop + 4 * kKeyPitch), widths[fn], kKeyH};
}

void Keyboard::rotateGrid(bool forward, uint32_t gap) {
  switch (stage_) {
    case Stage::kRow:
      row_ = forward ? (row_ + 1) % kRows : (row_ + kRows - 1) % kRows;
      return;
    case Stage::kTabs:
      category_ = forward ? (category_ + 1) % kCategoryCount : (category_ + kCategoryCount - 1) % kCategoryCount;
      return;
    case Stage::kKey: {
      // Past the end of a row it goes on to the next one.
      const uint8_t count = keyCount();
      for (uint8_t steps = gap < 25 ? 2 : 1; steps > 0; --steps) {
        selected_ = forward ? (selected_ + 1) % count : (selected_ + count - 1) % count;
      }
      row_ = rowOf(selected_);
      return;
    }
  }
}

void Keyboard::clickGrid() {
  if (stage_ == Stage::kTabs) {
    stage_ = Stage::kRow;
    row_ = kRowMiddle;
    return;
  }
  if (stage_ == Stage::kRow) {
    if (row_ == kRowTabs) {
      stage_ = Stage::kTabs;
      return;
    }
    // Rows are entered in the middle: at most five keys away.
    stage_ = Stage::kKey;
    selected_ = row_ == kRowFn ? kFnStart + 1 : (row_ - kRowDigits) * kColumns + 4;
    return;
  }

  const Key key = keyAt(selected_);
  switch (key.fn) {
    case Fn::kShift:
      entry_.pressShift();
      stage_ = Stage::kRow;
      row_ = kRowMiddle;
      return;
    case Fn::kBackspace:  // these three are often repeated: the knob stays
      erase();
      return;
    case Fn::kLeft:
      entry_.moveCursor(-1);
      return;
    case Fn::kRight:
      entry_.moveCursor(1);
      return;
    case Fn::kOk:
      finish(true);
      return;
    case Fn::kSpace:
    case Fn::kNewline:
    case Fn::kNone:
      break;
  }
  const bool capital = entry_.upper() && !entry_.locked() && key.fn == Fn::kNone && row_ != kRowDigits;
  textChanged(entry_.insert(key.insert != nullptr ? key.insert : key.label));
  if (capital) entry_.endShift();
  if (symbolsOnce_) {
    useGrid(false);
    return;
  }
  stage_ = Stage::kRow;
  if (row_ == kRowFn) row_ = kRowMiddle;
}

Keyboard::Rect Keyboard::highlightTarget() const {
  if (!grid_) return ringRect(selected_);
  if (stage_ == Stage::kKey) return keyRect(selected_);
  if (row_ == kRowTabs || stage_ == Stage::kTabs) return {5, kTabsTop - 1, theme::kWidth - 10, 17};
  return {static_cast<int16_t>(kGridLeft - 2), static_cast<int16_t>(kGridTop - 1 + (row_ - kRowDigits) * kKeyPitch),
          static_cast<int16_t>(kColumns * kKeyW + 2), kKeyH + 2};
}

void Keyboard::moveHighlight(uint32_t now) {
  const float k = 1.0f - expf(-min(0.1f, (now - lastStep_) / 1000.0f) * 26.0f);
  lastStep_ = now;
  const Rect r = highlightTarget();
  highlightX_ += (r.x - highlightX_) * k;
  highlightY_ += (r.y - highlightY_) * k;
  highlightW_ += (r.w - highlightW_) * k;
  highlightH_ += (r.h - highlightH_) * k;
}

void Keyboard::drawGrid(Gfx& gfx) {
  Canvas& c = gfx.canvas();

  // Text field: one line that scrolls with the cursor.
  gfx.card(8, kFieldTop, theme::kWidth - 16, kFieldShort, theme::kSurface, theme::kSurface, 10);
  const String text(entry_.text().c_str());
  const size_t cursor = entry_.cursor();
  String shown;
  if (options_.password) {
    const size_t chars = utf8::count(text.c_str());
    for (size_t i = 0; i < chars; ++i) shown += "\xE2\x80\xA2";  // •
    // Show the last typed character for a moment.
    if (chars > 0 && millis() - lastTyped_ < 900 && cursor == text.length()) {
      const size_t last = utf8::previous(text.c_str(), text.length());
      shown = shown.substring(0, (chars - 1) * 3) + text.substring(last);
    }
  } else {
    shown = text;
  }
  // Cursor position in the shown string.
  String before = text.substring(0, cursor);
  if (options_.password) {
    before = cursor == text.length() ? shown : shown.substring(0, utf8::count(before.c_str()) * 3);
  }
  shown.replace("\n", "\xE2\x86\xB5");
  before.replace("\n", "\xE2\x86\xB5");
  const int16_t fieldW = theme::kWidth - 38;
  size_t start = 0;
  int16_t width = gfx.textWidth(before.c_str(), Font::kBody);
  while (width > fieldW - 10 && start < before.length()) {
    width -= gfx.advance(Font::kBody, utf8::decode(before.c_str(), before.length(), start));
  }
  const String visible = shown.substring(start);
  if (visible.length() == 0) {
    gfx.textFit(prompt_.c_str(), 22, kFieldTop + 1, fieldW, Font::kBody, theme::kTextFaint);
  } else {
    gfx.textFit(visible.c_str(), 18, kFieldTop + 1, fieldW, Font::kBody, theme::kText);
  }
  if (movingCursor_ || (millis() / 500) % 2 == 0) c.fillRect(18 + width, kFieldTop + 3, 2, 17, theme::kAccent);

  // The row being chosen is outlined; the key being chosen is filled.
  moveHighlight(millis());
  if (stage_ != Stage::kKey && !movingCursor_) {
    c.fillSmoothRoundRect(highlightX_, highlightY_, highlightW_, highlightH_, 7, theme::kAccent);
  }
  if (stage_ != Stage::kKey && row_ == kRowTabs && !movingCursor_) {
    c.fillSmoothRoundRect(highlightX_ + 1.5f, highlightY_ + 1.5f, highlightW_ - 3, highlightH_ - 3, 6,
                          theme::kBackground);
  }

  // Category tabs.
  int16_t tabX = 8;
  for (uint8_t i = 0; i < kCategoryCount; ++i) {
    const int16_t w = gfx.textWidth(kCategories[i].tab, Font::kSmall) + 16;
    const bool chosen = i == category_;
    if (chosen) gfx.pill(tabX, kTabsTop + 1, w, 13, stage_ == Stage::kTabs ? theme::kAccent : theme::kAccentDim);
    gfx.text(kCategories[i].tab, tabX + w / 2, kTabsTop, Font::kSmall, chosen ? theme::kText : theme::kTextFaint,
             TC_DATUM);
    tabX += w + 2;
  }
  const char* mode = entry_.locked() ? "MAIÚSCULAS" : entry_.upper() ? "Maiúscula" : "";
  if (mode[0] != '\0') gfx.text(mode, theme::kWidth - 12, kTabsTop, Font::kSmall, theme::kAccent, TR_DATUM);

  for (uint8_t i = 0; i < keyCount(); ++i) {
    const Rect r = keyRect(i);
    const bool fn = i < kDigitKeys || i >= kFnStart;
    const bool inRow = stage_ == Stage::kRow && !movingCursor_ && rowOf(i) == row_;
    c.fillSmoothRoundRect(r.x, r.y, r.w, r.h, 5,
                          inRow ? theme::kAccentDim : fn ? theme::kSurfaceHigh : theme::kSurface);
  }
  if (stage_ == Stage::kKey && !movingCursor_) {
    c.fillSmoothRoundRect(highlightX_, highlightY_, highlightW_, highlightH_, 5, theme::kAccent);
  }
  for (uint8_t i = 0; i < keyCount(); ++i) {
    const Rect r = keyRect(i);
    const Key key = keyAt(i);
    const bool isSelected = stage_ == Stage::kKey && i == selected_;
    const bool active = key.fn == Fn::kShift && entry_.upper();
    const Font font = strlen(key.label) > 4 && key.fn == Fn::kNone ? Font::kSmall : Font::kBody;
    gfx.textFit(key.label, r.x + r.w / 2, r.y + (font == Font::kSmall ? 0 : -3), r.w - 2, font,
                isSelected ? theme::kAccentInk : active ? theme::kAccent : theme::kText, TC_DATUM);
  }
  gfx.hint(movingCursor_              ? "gire: mover o cursor · clique: pronto"
           : stage_ == Stage::kTabs   ? "gire: trocar o tipo · clique: pronto"
           : stage_ == Stage::kKey    ? "clique: digitar · segure: menu · botão: apagar"
           : entry_.text().empty()    ? "clique: abrir linha · segure: menu · botão: sair"
                                      : "clique: abrir linha · segure: menu · botão: apagar");
}

void Keyboard::draw(Gfx& gfx) {
  if (grid_) {
    drawGrid(gfx);
  } else {
    drawSmart(gfx);
  }
  menu_.draw(gfx);
}
