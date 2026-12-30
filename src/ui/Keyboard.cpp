#include "ui/Keyboard.h"

#include "core/AppManager.h"

namespace {
constexpr uint8_t kColumns = 10;
constexpr uint8_t kCharRows = 3;
constexpr uint8_t kCharKeys = kColumns * kCharRows;
constexpr int16_t kFieldTop = 24;
constexpr int16_t kFieldHeight = 27;
constexpr int16_t kTabsTop = 54;
constexpr int16_t kGridTop = 74;
constexpr int16_t kKeyH = 19;
constexpr int16_t kKeyW = 31;
constexpr int16_t kGridLeft = 5;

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
   {"1","2","3","4","5","6","7","8","9","0",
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

const char* const kMatrix = "\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}";
}  // namespace

void Keyboard::open(const Options& options, Done done) {
  options_ = options;
  done_ = std::move(done);
  text_ = options.initial;
  cursor_ = text_.length();
  category_ = 0;
  selected_ = 0;
  shift_ = false;
  caps_ = false;
  finished_ = false;
  lastStep_ = millis();
  int16_t x, y, w, h;
  keyRect(0, x, y, w, h);
  highlightX_ = x;
  highlightY_ = y;
  highlightW_ = w;
}

uint8_t Keyboard::keyCount() const {
  return kCharKeys + (options_.multiline ? 7 : 6);
}

Keyboard::Key Keyboard::keyAt(uint8_t index) const {
  if (index < kCharKeys) {
    const Category& category = kCategories[category_];
    const bool upper = shift_ || caps_;
    const char* label = category.keys[index];
    if (upper && category.upper[0] != nullptr && category.upper[index] != nullptr) {
      label = category.upper[index];
    }
    if (category_ == 5 && index == 28) return {"\\matrix", kMatrix, Fn::kNone};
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
  const uint8_t fn = index - kCharKeys;
  Key key = options_.multiline ? kMulti[fn] : kSingle[fn];
  if (key.fn == Fn::kOk) key.label = options_.okLabel;
  return key;
}

void Keyboard::keyRect(uint8_t index, int16_t& x, int16_t& y, int16_t& w, int16_t& h) const {
  h = kKeyH - 2;
  if (index < kCharKeys) {
    x = kGridLeft + (index % kColumns) * kKeyW;
    y = kGridTop + (index / kColumns) * kKeyH;
    w = kKeyW - 2;
    return;
  }
  // Function row: widths proportional to their role.
  static const uint8_t kSingleW[] = {34, 88, 38, 32, 32, 70};
  static const uint8_t kMultiW[] = {32, 70, 36, 30, 30, 32, 62};
  const uint8_t* widths = options_.multiline ? kMultiW : kSingleW;
  const uint8_t fn = index - kCharKeys;
  x = kGridLeft;
  for (uint8_t i = 0; i < fn; ++i) x += widths[i] + 2;
  y = kGridTop + kCharRows * kKeyH;
  w = widths[fn];
}

void Keyboard::insertText(const char* text) {
  const size_t length = strlen(text);
  if (text_.length() + length > options_.maxBytes) {
    services_->apps->toast("Limite de texto atingido", theme::kWarning);
    return;
  }
  text_ = text_.substring(0, cursor_) + text + text_.substring(cursor_);
  cursor_ += length;
  lastTyped_ = millis();
}

void Keyboard::backspace() {
  if (cursor_ == 0) return;
  lastDelete_ = millis();
  const size_t start = utf8::previous(text_.c_str(), cursor_);
  text_ = text_.substring(0, start) + text_.substring(cursor_);
  cursor_ = start;
}

void Keyboard::press(const Key& key) {
  switch (key.fn) {
    case Fn::kShift:
      if (caps_) {
        caps_ = false;
        shift_ = false;
      } else if (shift_) {
        caps_ = true;  // second tap locks
        shift_ = false;
      } else {
        shift_ = true;
      }
      return;
    case Fn::kBackspace:
      backspace();
      return;
    case Fn::kLeft:
      cursor_ = utf8::previous(text_.c_str(), cursor_);
      return;
    case Fn::kRight:
      if (cursor_ < text_.length()) cursor_ += utf8::length(static_cast<uint8_t>(text_[cursor_]));
      return;
    case Fn::kOk:
      finish(true);
      return;
    case Fn::kSpace:
    case Fn::kNewline:
    case Fn::kNone:
      insertText(key.insert != nullptr ? key.insert : key.label);
      if (shift_ && key.fn == Fn::kNone) shift_ = false;
      return;
  }
}

void Keyboard::finish(bool accepted) {
  if (finished_) return;
  finished_ = true;
  Done done = done_;
  const String text = text_;
  services_->apps->pop();
  if (done) done(accepted, text);
}

void Keyboard::onExit() {
  // Do not keep secrets in RAM longer than needed.
  if (options_.password) {
    for (size_t i = 0; i < text_.length(); ++i) text_.setCharAt(i, '\0');
  }
  text_ = String();
  options_.initial = String();
}

bool Keyboard::handle(const InputEvent& event) {
  const uint8_t count = keyCount();
  switch (event.type) {
    case InputEventType::kRotateClockwise:
    case InputEventType::kRotateCounterClockwise: {
      // Faster spins move further: 1, 2 or 3 keys per detent.
      const uint32_t gap = event.atMillis - lastRotate_;
      lastRotate_ = event.atMillis;
      const uint8_t stepSize = gap < 25 ? 3 : gap < 60 ? 2 : 1;
      const bool forward = event.type == InputEventType::kRotateClockwise;
      for (uint8_t i = 0; i < stepSize; ++i) {
        selected_ = forward ? (selected_ + 1) % count : (selected_ + count - 1) % count;
      }
      return true;
    }
    case InputEventType::kPrimaryClick:
      press(keyAt(selected_));
      return true;
    case InputEventType::kPrimaryLongPress:
      category_ = (category_ + 1) % kCategoryCount;
      shift_ = false;
      return true;
    case InputEventType::kBackClick:
      // On an empty field it leaves, unless it was still deleting.
      if (text_.length() == 0 && millis() - lastDelete_ > 700) {
        finish(false);
      } else {
        backspace();
      }
      return true;
    case InputEventType::kBackLongPress:
      finish(false);
      return true;
  }
  return false;
}

bool Keyboard::animating() const {
  int16_t x, y, w, h;
  keyRect(selected_, x, y, w, h);
  return fabsf(highlightX_ - x) > 0.5f || fabsf(highlightY_ - y) > 0.5f ||
         fabsf(highlightW_ - w) > 0.5f || millis() - lastTyped_ < 600;
}

void Keyboard::draw(Gfx& gfx) {
  Canvas& c = gfx.canvas();

  // Text field.
  gfx.card(8, kFieldTop, theme::kWidth - 16, kFieldHeight, theme::kSurface, theme::kSurface, 10);
  String shown;
  if (options_.password) {
    const size_t chars = utf8::count(text_.c_str());
    for (size_t i = 0; i < chars; ++i) shown += "\xE2\x80\xA2";  // •
    // Show the last typed character for a moment.
    if (chars > 0 && millis() - lastTyped_ < 600 && cursor_ == text_.length()) {
      const size_t last = utf8::previous(text_.c_str(), text_.length());
      shown = shown.substring(0, (chars - 1) * 3) + text_.substring(last);
    }
  } else {
    shown = text_;
  }
  shown.replace("\n", "\xE2\x86\xB5");
  // Cursor position in the shown string.
  size_t cursorShown = cursor_;
  if (options_.password) cursorShown = utf8::count(text_.substring(0, cursor_).c_str()) * 3;
  if (options_.password && cursor_ == text_.length()) cursorShown = shown.length();

  // Scroll horizontally so the cursor stays visible.
  const int16_t fieldW = theme::kWidth - 38;
  String before = shown.substring(0, cursorShown);
  size_t start = 0;
  while (gfx.textWidth(before.c_str() + start, Font::kBody) > fieldW - 10 && start < before.length()) {
    start += utf8::length(static_cast<uint8_t>(before[start]));
  }
  const String visible = shown.substring(start);
  if (visible.length() == 0) {
    gfx.textFit(options_.prompt, 22, kFieldTop + 3, fieldW, Font::kBody, theme::kTextFaint);
  } else {
    gfx.textFit(visible.c_str(), 18, kFieldTop + 3, fieldW, Font::kBody, theme::kText);
  }
  const int16_t cursorX = 18 + gfx.textWidth(before.c_str() + start, Font::kBody);
  if ((millis() / 500) % 2 == 0) c.fillRect(cursorX, kFieldTop + 5, 2, 17, theme::kAccent);

  // Category tabs.
  int16_t tabX = 8;
  for (uint8_t i = 0; i < kCategoryCount; ++i) {
    const int16_t w = gfx.textWidth(kCategories[i].tab, Font::kSmall) + 16;
    if (i == category_) gfx.pill(tabX, kTabsTop, w, 17, theme::kAccentDim);
    gfx.text(kCategories[i].tab, tabX + w / 2, kTabsTop + 1, Font::kSmall,
             i == category_ ? theme::kText : theme::kTextFaint, TC_DATUM);
    tabX += w + 2;
  }
  const char* mode = caps_ ? "MAIÚSCULAS" : shift_ ? "Maiúscula" : "";
  if (mode[0] != '\0') {
    gfx.text(mode, theme::kWidth - 12, kTabsTop + 1, Font::kSmall, theme::kAccent, TR_DATUM);
  }

  // Highlight glides to the selected key.
  const uint32_t now = millis();
  const float k = 1.0f - expf(-min(0.1f, (now - lastStep_) / 1000.0f) * 26.0f);
  lastStep_ = now;
  int16_t sx, sy, sw, sh;
  keyRect(selected_, sx, sy, sw, sh);
  highlightX_ += (sx - highlightX_) * k;
  highlightY_ += (sy - highlightY_) * k;
  highlightW_ += (sw - highlightW_) * k;

  for (uint8_t i = 0; i < keyCount(); ++i) {
    int16_t x, y, w, h;
    keyRect(i, x, y, w, h);
    const Key key = keyAt(i);
    const bool fn = key.fn != Fn::kNone;
    c.fillSmoothRoundRect(x, y, w, h, 5, fn ? theme::kSurfaceHigh : theme::kSurface);
  }
  c.fillSmoothRoundRect(highlightX_, highlightY_, highlightW_, kKeyH - 2, 5, theme::kAccent);
  for (uint8_t i = 0; i < keyCount(); ++i) {
    int16_t x, y, w, h;
    keyRect(i, x, y, w, h);
    const Key key = keyAt(i);
    const bool isSelected = i == selected_;
    const bool active = key.fn == Fn::kShift && (shift_ || caps_);
    const Font font = strlen(key.label) > 4 && key.fn == Fn::kNone ? Font::kSmall : Font::kBody;
    const int16_t ty = y + (font == Font::kSmall ? 1 : -2);
    gfx.textFit(key.label, x + w / 2, ty, w - 2, font,
                isSelected ? theme::kAccentInk : active ? theme::kAccent : theme::kText,
                TC_DATUM);
  }
  gfx.hint(text_.length() == 0 ? "clique: digitar · segure: símbolos · botão: sair"
                               : "clique: digitar · segure: símbolos · botão: apagar");
}
