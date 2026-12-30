#include "ui/RichText.h"

namespace {
constexpr int16_t kParagraphGap = 6;
constexpr int16_t kCodePad = 3;
constexpr int16_t kCodeInset = 6;
constexpr int16_t kLeading = 2;

struct TexSymbol {
  const char* name;
  const char* text;
};

// Common LaTeX commands and the Unicode the fonts can draw.
const TexSymbol kTexSymbols[] = {
    {"alpha", "α"},     {"beta", "β"},      {"gamma", "γ"},     {"delta", "δ"},
    {"epsilon", "ε"},   {"varepsilon", "ε"}, {"zeta", "ζ"},     {"eta", "η"},
    {"theta", "θ"},     {"vartheta", "ϑ"},  {"iota", "ι"},      {"kappa", "κ"},
    {"lambda", "λ"},    {"mu", "μ"},        {"nu", "ν"},        {"xi", "ξ"},
    {"pi", "π"},        {"rho", "ρ"},       {"sigma", "σ"},     {"tau", "τ"},
    {"upsilon", "υ"},   {"phi", "φ"},       {"varphi", "ϕ"},    {"chi", "χ"},
    {"psi", "ψ"},       {"omega", "ω"},     {"Gamma", "Γ"},     {"Delta", "Δ"},
    {"Theta", "Θ"},     {"Lambda", "Λ"},    {"Xi", "Ξ"},        {"Pi", "Π"},
    {"Sigma", "Σ"},     {"Upsilon", "Υ"},   {"Phi", "Φ"},       {"Psi", "Ψ"},
    {"Omega", "Ω"},     {"infty", "∞"},     {"sum", "∑"},       {"prod", "∏"},
    {"int", "∫"},       {"iint", "∬"},      {"iiint", "∭"},     {"oint", "∮"},
    {"partial", "∂"},   {"nabla", "∇"},     {"pm", "±"},        {"mp", "∓"},
    {"times", "×"},     {"div", "÷"},       {"cdot", "⋅"},      {"ast", "∗"},
    {"le", "≤"},        {"leq", "≤"},       {"ge", "≥"},        {"geq", "≥"},
    {"ne", "≠"},        {"neq", "≠"},       {"approx", "≈"},    {"equiv", "≡"},
    {"sim", "∼"},       {"propto", "∝"},    {"ll", "≪"},        {"gg", "≫"},
    {"in", "∈"},        {"notin", "∉"},     {"ni", "∋"},        {"subset", "⊂"},
    {"supset", "⊃"},    {"subseteq", "⊆"},  {"supseteq", "⊇"},  {"cup", "∪"},
    {"cap", "∩"},       {"forall", "∀"},    {"exists", "∃"},    {"nexists", "∄"},
    {"emptyset", "∅"},  {"varnothing", "∅"}, {"to", "→"},       {"rightarrow", "→"},
    {"leftarrow", "←"}, {"gets", "←"},      {"leftrightarrow", "↔"}, {"uparrow", "↑"},
    {"downarrow", "↓"}, {"Rightarrow", "⇒"}, {"implies", "⇒"},  {"Leftarrow", "⇐"},
    {"Leftrightarrow", "⇔"}, {"iff", "⇔"}, {"mapsto", "→"},    {"angle", "∠"},
    {"perp", "⊥"},      {"parallel", "‖"},  {"land", "∧"},      {"wedge", "∧"},
    {"lor", "∨"},       {"vee", "∨"},       {"oplus", "⊕"},     {"otimes", "⊗"},
    {"therefore", "∴"}, {"because", "∵"},   {"aleph", "ℵ"},     {"prime", "′"},
    {"degree", "°"},    {"circ", "°"},      {"ldots", "…"},     {"dots", "…"},
    {"cdots", "⋅⋅⋅"},   {"quad", "  "},     {"qquad", "    "},  {"neg", "¬"},
    {"lnot", "¬"},      {"bullet", "•"},    {"star", "*"},      {"hbar", "h"},
    {"ell", "l"},       {"Re", "Re"},       {"Im", "Im"},       {"sin", "sin"},
    {"cos", "cos"},     {"tan", "tan"},     {"log", "log"},     {"ln", "ln"},
    {"exp", "exp"},     {"lim", "lim"},     {"max", "max"},     {"min", "min"},
    {"det", "det"},     {"mod", "mod"},     {"lfloor", "⌊"},    {"rfloor", "⌋"},
    {"langle", "⟨"},    {"rangle", "⟩"},    {"vert", "|"},      {"mid", "|"},
};

const char* superscript(char c) {
  switch (c) {
    case '0': return "⁰";
    case '1': return "¹";
    case '2': return "²";
    case '3': return "³";
    case '4': return "⁴";
    case '5': return "⁵";
    case '6': return "⁶";
    case '7': return "⁷";
    case '8': return "⁸";
    case '9': return "⁹";
    case '+': return "⁺";
    case '-': return "⁻";
    case '=': return "⁼";
    case '(': return "⁽";
    case ')': return "⁾";
    case 'n': return "ⁿ";
    case 'i': return "ⁱ";
    default: return nullptr;
  }
}

const char* subscript(char c) {
  switch (c) {
    case '0': return "₀";
    case '1': return "₁";
    case '2': return "₂";
    case '3': return "₃";
    case '4': return "₄";
    case '5': return "₅";
    case '6': return "₆";
    case '7': return "₇";
    case '8': return "₈";
    case '9': return "₉";
    case '+': return "₊";
    case '-': return "₋";
    case '=': return "₌";
    case '(': return "₍";
    case ')': return "₎";
    default: return nullptr;
  }
}

bool isAlpha(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

uint8_t utf8Length(uint8_t lead) {
  if (lead < 0x80) return 1;
  if ((lead & 0xE0) == 0xC0) return 2;
  if ((lead & 0xF0) == 0xE0) return 3;
  if ((lead & 0xF8) == 0xF0) return 4;
  return 1;
}

// Reads one TeX argument at s[i]: a {group}, a \command or one character.
bool readArgument(const char* s, size_t n, size_t& i, size_t& start, size_t& length) {
  while (i < n && s[i] == ' ') ++i;
  if (i >= n) return false;
  if (s[i] == '{') {
    int depth = 1;
    size_t j = i + 1;
    while (j < n && depth > 0) {
      if (s[j] == '{') ++depth;
      if (s[j] == '}') --depth;
      ++j;
    }
    start = i + 1;
    length = (depth == 0 ? j - 1 : j) - start;
    i = j;
    return true;
  }
  if (s[i] == '\\') {
    size_t j = i + 1;
    while (j < n && isAlpha(s[j])) ++j;
    if (j == i + 1 && j < n) ++j;
    start = i;
    length = j - i;
    i = j;
    return true;
  }
  start = i;
  length = min<size_t>(utf8Length(static_cast<uint8_t>(s[i])), n - i);
  i += length;
  return true;
}

bool simpleToken(const PString& text) {
  if (text.empty() || text.size() > 6) return false;
  for (char c : text) {
    if (c == ' ' || c == '+' || c == '-' || c == '/' || c == '*' || c == '=') return false;
  }
  return true;
}

void scripted(const PString& value, bool super, PString& out) {
  PString mapped;
  bool ok = !value.empty();
  for (char c : value) {
    const char* m = super ? superscript(c) : subscript(c);
    if (m == nullptr) {
      ok = false;
      break;
    }
    mapped += m;
  }
  if (ok) {
    out += mapped;
    return;
  }
  out += super ? '^' : '_';
  if (value.size() == 1) {
    out += value;
  } else {
    out += '(';
    out += value;
    out += ')';
  }
}

// Replacement for characters the fonts do not have (nullptr: drop it).
const char* replacement(uint32_t cp) {
  switch (cp) {
    case 0x00A0:
    case 0x2002:
    case 0x2003:
    case 0x2009:
    case 0x202F:
      return " ";
    case 0x2010:
    case 0x2011:
    case 0x2012:
    case 0x2015:
    case 0x2212:
      return "-";
    case 0x2705:
    case 0x2714:
    case 0x2611:
      return "✓";
    case 0x274C:
    case 0x2716:
    case 0x2717:
    case 0x2612:
      return "✗";
    case 0x26A0:
    case 0x2757:
      return "!";
    case 0x2753:
      return "?";
    case 0x27A1:
    case 0x2794:
    case 0x279C:
      return "→";
    case 0x2B50:
    case 0x2605:
    case 0x2606:
      return "*";
    case 0x25AA:
    case 0x25AB:
    case 0x25E6:
    case 0x2023:
    case 0x2043:
    case 0x25B8:
    case 0x25B9:
      return "•";
    case 0x2219:
    case 0x22C5:
      return "·";
    case 0x22EF:
      return "...";
    case 0x2032:
      return "'";
    case 0x2033:
      return "\"";
    case 0x27E8:
      return "<";
    case 0x27E9:
      return ">";
    case 0x230A:
    case 0x230B:
      return "|";
    default:
      break;
  }
  if (cp >= 0x2500 && cp <= 0x2501) return "-";
  if (cp >= 0x2502 && cp <= 0x2503) return "|";
  if (cp >= 0x2504 && cp <= 0x257F) return "+";
  return nullptr;
}

uint16_t colorFor(uint8_t style, uint16_t text) {
  switch (style) {
    case RichText::kHeading:
    case RichText::kMarker:
    case RichText::kCode:
      return theme::kAccent;
    case RichText::kQuote:
      return theme::kTextMuted;
    case RichText::kMath:
    case RichText::kLink:
      return theme::kInfo;
    default:
      return text;
  }
}
}  // namespace

Font RichText::fontFor(uint8_t style) {
  switch (style) {
    case kBold:
    case kHeading:
      return Font::kBold;
    case kCode:
    case kCodeBlock:
      return Font::kMono;
    default:
      return Font::kBody;
  }
}

void RichText::clear() {
  text_.clear();
  spans_.clear();
  fragments_.clear();
  lines_.clear();
  blockStart_ = 0;
  y_ = 0;
  height_ = 0;
  contentWidth_ = 0;
  pendingGap_ = false;
  lastKind_ = kParagraph;
}

void RichText::texToUnicode(const char* s, size_t n, PString& out) {
  size_t i = 0;
  while (i < n) {
    const char c = s[i];
    if (c == '\\') {
      size_t j = i + 1;
      while (j < n && isAlpha(s[j])) ++j;
      if (j == i + 1) {
        // Escaped symbol or spacing command.
        const char next = i + 1 < n ? s[i + 1] : ' ';
        if (next == '{' || next == '}' || next == '%' || next == '&' || next == '#' || next == '_' ||
            next == '$') {
          out += next;
        } else if (next == ',' || next == ';' || next == ':' || next == ' ' || next == '\\') {
          out += ' ';
        }
        i += 2;
        continue;
      }
      const PString command(s + i + 1, j - i - 1);
      i = j;
      size_t start = 0;
      size_t length = 0;
      if (command == "frac" || command == "dfrac" || command == "tfrac") {
        PString a;
        PString b;
        if (readArgument(s, n, i, start, length)) texToUnicode(s + start, length, a);
        if (readArgument(s, n, i, start, length)) texToUnicode(s + start, length, b);
        if (simpleToken(a)) {
          out += a;
        } else {
          out += '(';
          out += a;
          out += ')';
        }
        out += '/';
        if (simpleToken(b)) {
          out += b;
        } else {
          out += '(';
          out += b;
          out += ')';
        }
      } else if (command == "sqrt") {
        PString index;
        if (i < n && s[i] == '[') {
          const size_t close = PString(s + i, n - i).find(']');
          if (close != PString::npos) {
            index.assign(s + i + 1, close - 1);
            i += close + 1;
          }
        }
        PString radicand;
        if (readArgument(s, n, i, start, length)) texToUnicode(s + start, length, radicand);
        if (index == "3") {
          out += "∛";
        } else if (index == "4") {
          out += "∜";
        } else {
          if (!index.empty()) scripted(index, true, out);
          out += "√";
        }
        if (simpleToken(radicand)) {
          out += radicand;
        } else {
          out += '(';
          out += radicand;
          out += ')';
        }
      } else if (command == "mathbb") {
        if (readArgument(s, n, i, start, length) && length > 0) {
          switch (s[start]) {
            case 'R': out += "ℝ"; break;
            case 'N': out += "ℕ"; break;
            case 'Z': out += "ℤ"; break;
            case 'Q': out += "ℚ"; break;
            case 'C': out += "ℂ"; break;
            default: out.append(s + start, length); break;
          }
        }
      } else if (command == "text" || command == "textrm" || command == "mathrm" ||
                 command == "mathbf" || command == "mathit" || command == "mathsf" ||
                 command == "mathcal" || command == "operatorname" || command == "boldsymbol" ||
                 command == "textbf" || command == "emph") {
        if (readArgument(s, n, i, start, length)) texToUnicode(s + start, length, out);
      } else if (command == "left" || command == "right" || command == "big" || command == "Big" ||
                 command == "bigl" || command == "bigr" || command == "Bigl" || command == "Bigr" ||
                 command == "displaystyle" || command == "limits" || command == "nolimits") {
        if (i < n && s[i] == '.') ++i;  // \left. is an invisible delimiter
      } else {
        bool found = false;
        for (const TexSymbol& symbol : kTexSymbols) {
          if (command == symbol.name) {
            out += symbol.text;
            found = true;
            break;
          }
        }
        if (!found) out += command;
      }
      continue;
    }
    if (c == '^' || c == '_') {
      ++i;
      size_t start = 0;
      size_t length = 0;
      PString value;
      if (readArgument(s, n, i, start, length)) texToUnicode(s + start, length, value);
      scripted(value, c == '^', out);
      continue;
    }
    if (c == '{' || c == '}') {
      ++i;
      continue;
    }
    if (c == '&' || c == '~') {
      out += ' ';
      ++i;
      continue;
    }
    out += c;
    ++i;
  }
}

void RichText::appendCodepoint(Gfx& gfx, uint32_t cp, uint8_t style) {
  char bytes[4];
  const uint8_t length = utf8::encode(cp, bytes);
  append(gfx, bytes, length, style, false);
}

void RichText::append(Gfx& gfx, const char* source, size_t length, uint8_t style, bool sanitize) {
  if (length == 0) return;
  const uint32_t before = static_cast<uint32_t>(text_.size());
  if (!sanitize) {
    text_.append(source, length);
  } else {
    const Font font = fontFor(style);
    size_t index = 0;
    while (index < length) {
      const size_t start = index;
      const uint32_t cp = utf8::decode(source, length, index);
      if (cp == '\t') {
        text_.append(style == kCodeBlock ? "    " : " ");
        continue;
      }
      if (cp < 0x20 || cp == 0xFE0F || cp == 0xFE0E || (cp >= 0x200B && cp <= 0x200F) || cp == 0x00AD) {
        continue;
      }
      if (cp != 0xFFFD && gfx.hasGlyph(font, cp)) {
        text_.append(source + start, index - start);
        continue;
      }
      const char* swap = replacement(cp);
      if (swap != nullptr) text_.append(swap);
    }
  }
  const uint32_t after = static_cast<uint32_t>(text_.size());
  if (after == before) return;
  if (!spans_.empty() && spans_.back().style == style && spans_.back().end == before) {
    spans_.back().end = after;
  } else {
    spans_.push_back({before, after, style});
  }
}

void RichText::parseInline(Gfx& gfx, const char* s, size_t n, uint8_t base) {
  bool bold = false;
  auto style = [&]() -> uint8_t {
    if (base == kHeading) return kHeading;
    return bold ? static_cast<uint8_t>(kBold) : base;
  };
  size_t literal = 0;
  size_t i = 0;
  auto flush = [&](size_t upTo) {
    if (upTo > literal) append(gfx, s + literal, upTo - literal, style());
  };
  auto findFrom = [&](size_t from, const char* needle) -> size_t {
    const size_t length = strlen(needle);
    for (size_t k = from; k + length <= n; ++k) {
      if (memcmp(s + k, needle, length) == 0) return k;
    }
    return SIZE_MAX;
  };
  auto math = [&](size_t start, size_t end) {
    PString converted;
    texToUnicode(s + start, end - start, converted);
    append(gfx, converted.data(), converted.size(), kMath);
  };

  while (i < n) {
    const char c = s[i];
    const char next = i + 1 < n ? s[i + 1] : '\0';

    if (c == '\\' && (next == '(' || next == '[')) {
      const size_t close = findFrom(i + 2, next == '(' ? "\\)" : "\\]");
      if (close != SIZE_MAX) {
        flush(i);
        math(i + 2, close);
        i = literal = close + 2;
        continue;
      }
    }
    if (c == '\\' && next != '\0' && strchr("\\`*_{}[]()#+-.!|$>~", next) != nullptr) {
      flush(i);
      append(gfx, s + i + 1, 1, style());
      i = literal = i + 2;
      continue;
    }
    if (c == '`') {
      const size_t close = findFrom(i + 1, "`");
      if (close != SIZE_MAX && close > i + 1) {
        flush(i);
        append(gfx, s + i + 1, close - i - 1, kCode);
        i = literal = close + 1;
        continue;
      }
    }
    if ((c == '*' && next == '*') || (c == '_' && next == '_')) {
      const char pair[3] = {c, c, '\0'};
      if (bold || findFrom(i + 2, pair) != SIZE_MAX) {
        flush(i);
        bold = !bold;
        i = literal = i + 2;
        continue;
      }
    }
    if (c == '*' && next != ' ' && next != '\0') {
      // *emphasis*: the fonts have no italics, so only the markers go away.
      size_t close = SIZE_MAX;
      for (size_t k = i + 2; k < n; ++k) {
        if (s[k] == '*' && s[k - 1] != ' ' && (k + 1 >= n || s[k + 1] != '*')) {
          close = k;
          break;
        }
      }
      if (close != SIZE_MAX) {
        flush(i);
        append(gfx, s + i + 1, close - i - 1, style());
        i = literal = close + 1;
        continue;
      }
    }
    if (c == '$') {
      if (next == '$') {
        const size_t close = findFrom(i + 2, "$$");
        if (close != SIZE_MAX) {
          flush(i);
          math(i + 2, close);
          i = literal = close + 2;
          continue;
        }
      } else if (next != ' ' && next != '\0') {
        size_t close = SIZE_MAX;
        for (size_t k = i + 2; k < n; ++k) {
          if (s[k] == '$' && s[k - 1] != ' ' && (k + 1 >= n || s[k + 1] < '0' || s[k + 1] > '9')) {
            close = k;
            break;
          }
        }
        if (close != SIZE_MAX) {
          flush(i);
          math(i + 1, close);
          i = literal = close + 1;
          continue;
        }
      }
    }
    if (c == '[') {
      const size_t close = findFrom(i + 1, "](");
      if (close != SIZE_MAX) {
        const size_t end = findFrom(close + 2, ")");
        if (end != SIZE_MAX) {
          flush(i);
          append(gfx, s + i + 1, close - i - 1, kLink);
          i = literal = end + 1;
          continue;
        }
      }
    }
    i += utf8Length(static_cast<uint8_t>(c));
  }
  flush(min(i, n));
}

void RichText::gap(int16_t pixels) {
  if (y_ > 0) y_ += pixels;
}

void RichText::emitLine(Gfx& gfx, Kind kind, int16_t indent, uint32_t start, uint32_t end,
                        size_t& spanIndex) {
  while (end > start && text_[end - 1] == ' ') --end;
  Line line{};
  line.fragment = static_cast<uint32_t>(fragments_.size());
  line.y = y_;
  line.indent = indent;
  line.kind = kind;
  int16_t x = 0;
  int16_t tallest = 0;
  while (spanIndex > 0 && (spanIndex >= spans_.size() || spans_[spanIndex].start > start)) --spanIndex;
  for (size_t k = spanIndex; k < spans_.size(); ++k) {
    const Span& span = spans_[k];
    if (span.end <= start) {
      spanIndex = k + 1;
      continue;
    }
    if (span.start >= end) break;
    const uint32_t from = max(start, span.start);
    const uint32_t to = min(end, span.end);
    if (to <= from) continue;
    Fragment fragment{from, static_cast<uint16_t>(to - from), x, span.style};
    fragments_.push_back(fragment);
    x += gfx.measure(text_.data() + from, to - from, fontFor(span.style));
    tallest = max<int16_t>(tallest, gfx.height(fontFor(span.style)));
  }
  if (tallest == 0) tallest = gfx.height(kind == kCodeLine || kind == kTableLine ? Font::kMono : Font::kBody);
  line.count = static_cast<uint16_t>(fragments_.size() - line.fragment);
  line.height = tallest + (kind == kCodeLine || kind == kTableLine ? 1 : kLeading);
  lines_.push_back(line);
  y_ += line.height;
  const int16_t inset = kind == kCodeLine ? kCodeInset : 0;
  contentWidth_ = max<int16_t>(contentWidth_, indent + inset + x);
}

void RichText::addBlock(Gfx& gfx, Kind kind, int16_t indent, const char* marker) {
  // Vertical rhythm between blocks.
  if (kind == kCodeLine && lastKind_ != kCodeLine) {
    gap(pendingGap_ ? kParagraphGap : 4);
    pendingGap_ = false;
    y_ += kCodePad;
  } else if (kind != kCodeLine && lastKind_ == kCodeLine) {
    y_ += kCodePad;
  }
  if (pendingGap_) {
    gap(kParagraphGap);
    pendingGap_ = false;
  }
  if (kind == kHeadingLine) gap(3);
  lastKind_ = kind;

  if (kind == kRule) {
    Line line{static_cast<uint32_t>(fragments_.size()), 0, y_, 9, 0, kRule};
    lines_.push_back(line);
    y_ += 9;
    return;
  }

  const uint32_t start = blockStart_;
  const uint32_t end = static_cast<uint32_t>(text_.size());
  uint32_t markerOffset = 0;
  uint16_t markerLength = 0;
  if (marker != nullptr) {
    markerOffset = end;
    text_.append(marker);
    markerLength = static_cast<uint16_t>(text_.size() - end);
  }
  const bool code = kind == kCodeLine || kind == kTableLine;
  const int16_t available = width_ - indent - (kind == kCodeLine ? 2 * kCodeInset : 0);
  const size_t firstLine = lines_.size();

  size_t spanIndex = 0;
  size_t styleIndex = 0;
  uint32_t lineStart = start;
  uint32_t pos = start;
  uint32_t breakAt = 0;
  int32_t x = 0;
  while (pos < end) {
    while (styleIndex < spans_.size() && pos >= spans_[styleIndex].end) ++styleIndex;
    const uint8_t style = styleIndex < spans_.size() ? spans_[styleIndex].style : static_cast<uint8_t>(kPlain);
    size_t next = pos;
    const uint32_t cp = utf8::decode(text_.data(), end, next);
    const int16_t advance = gfx.advance(fontFor(style), cp);
    if (x + advance > available && pos > lineStart) {
      const uint32_t cut = (!code && breakAt > lineStart) ? breakAt : pos;
      emitLine(gfx, kind, indent, lineStart, cut, spanIndex);
      lineStart = cut;
      while (!code && lineStart < end && text_[lineStart] == ' ') ++lineStart;
      pos = lineStart;
      x = 0;
      breakAt = 0;
      styleIndex = 0;
      continue;
    }
    x += advance;
    if (cp == ' ') breakAt = static_cast<uint32_t>(next);
    pos = static_cast<uint32_t>(next);
  }
  emitLine(gfx, kind, indent, lineStart, end, spanIndex);

  if (markerLength > 0) {
    // The marker hangs left of the first line's content.
    Line& first = lines_[firstLine];
    const int16_t markerWidth = gfx.measure(text_.data() + markerOffset, markerLength, Font::kBody);
    Fragment fragment{markerOffset, markerLength, static_cast<int16_t>(-markerWidth - 5), kMarker};
    fragments_.insert(fragments_.begin() + first.fragment, fragment);
    ++first.count;
    for (size_t k = firstLine + 1; k < lines_.size(); ++k) ++lines_[k].fragment;
  }
  spans_.clear();
  blockStart_ = static_cast<uint32_t>(text_.size());
}

void RichText::layout(Gfx& gfx, const char* text, size_t length, int16_t width, bool markdown) {
  clear();
  width_ = width;
  bool inCode = false;
  size_t index = 0;
  while (index <= length) {
    size_t end = index;
    while (end < length && text[end] != '\n') ++end;
    size_t lineLength = end - index;
    if (lineLength > 0 && text[index + lineLength - 1] == '\r') --lineLength;
    const char* line = text + index;
    const size_t nextIndex = end + 1;

    blockStart_ = static_cast<uint32_t>(text_.size());
    spans_.clear();

    if (!markdown) {
      append(gfx, line, lineLength, kPlain);
      addBlock(gfx, kParagraph, 0, nullptr);
      index = nextIndex;
      continue;
    }

    size_t lead = 0;
    while (lead < lineLength && line[lead] == ' ') ++lead;
    const char* rest = line + lead;
    const size_t restLength = lineLength - lead;
    const bool fence = restLength >= 3 && memcmp(rest, "```", 3) == 0;

    if (inCode) {
      if (fence) {
        inCode = false;
        pendingGap_ = true;
      } else {
        append(gfx, line, lineLength, kCodeBlock);
        addBlock(gfx, kCodeLine, 0, nullptr);
      }
      index = nextIndex;
      continue;
    }
    if (fence) {
      inCode = true;
      index = nextIndex;
      continue;
    }
    if (restLength == 0) {
      if (y_ > 0) pendingGap_ = true;
      index = nextIndex;
      continue;
    }

    // Heading.
    size_t hashes = 0;
    while (hashes < restLength && rest[hashes] == '#') ++hashes;
    if (hashes >= 1 && hashes <= 6 && hashes < restLength && rest[hashes] == ' ') {
      parseInline(gfx, rest + hashes + 1, restLength - hashes - 1, kHeading);
      addBlock(gfx, kHeadingLine, 0, nullptr);
      index = nextIndex;
      continue;
    }

    // Horizontal rule.
    if (restLength >= 3 && (rest[0] == '-' || rest[0] == '*' || rest[0] == '_')) {
      bool rule = true;
      size_t count = 0;
      for (size_t k = 0; k < restLength; ++k) {
        if (rest[k] == rest[0]) {
          ++count;
        } else if (rest[k] != ' ') {
          rule = false;
          break;
        }
      }
      if (rule && count >= 3) {
        addBlock(gfx, kRule, 0, nullptr);
        index = nextIndex;
        continue;
      }
    }

    // Lists.
    const int16_t level = static_cast<int16_t>(min<size_t>(3, lead / 2));
    if (restLength >= 2 && (rest[0] == '-' || rest[0] == '*' || rest[0] == '+') && rest[1] == ' ') {
      parseInline(gfx, rest + 2, restLength - 2, kPlain);
      addBlock(gfx, kListItem, static_cast<int16_t>(14 + level * 12), "•");
      index = nextIndex;
      continue;
    }
    size_t digits = 0;
    while (digits < restLength && digits < 3 && rest[digits] >= '0' && rest[digits] <= '9') ++digits;
    if (digits > 0 && digits + 1 < restLength && (rest[digits] == '.' || rest[digits] == ')') &&
        rest[digits + 1] == ' ') {
      char marker[8];
      memcpy(marker, rest, digits);
      marker[digits] = '.';
      marker[digits + 1] = '\0';
      parseInline(gfx, rest + digits + 2, restLength - digits - 2, kPlain);
      addBlock(gfx, kListItem, static_cast<int16_t>(20 + level * 12), marker);
      index = nextIndex;
      continue;
    }

    // Quote.
    if (rest[0] == '>') {
      const size_t skip = restLength > 1 && rest[1] == ' ' ? 2 : 1;
      parseInline(gfx, rest + skip, restLength - skip, kQuote);
      addBlock(gfx, kQuoteLine, 10, nullptr);
      index = nextIndex;
      continue;
    }

    // Table rows are shown monospaced; separator rows are skipped.
    if (rest[0] == '|') {
      bool separator = true;
      for (size_t k = 0; k < restLength; ++k) {
        if (strchr("|:- ", rest[k]) == nullptr) {
          separator = false;
          break;
        }
      }
      if (!separator) {
        append(gfx, rest, restLength, kCodeBlock);
        addBlock(gfx, kTableLine, 0, nullptr);
      }
      index = nextIndex;
      continue;
    }

    parseInline(gfx, rest, restLength, kPlain);
    addBlock(gfx, kParagraph, 0, nullptr);
    index = nextIndex;
  }
  if (lastKind_ == kCodeLine) y_ += kCodePad;
  height_ = y_;
}

void RichText::draw(Gfx& gfx, int16_t x, int16_t y, int16_t clipTop, int16_t clipBottom,
                    uint16_t textColor) const {
  Canvas& canvas = gfx.canvas();
  // Pass 1: backgrounds (code boxes extend into the padding around them).
  // One rounded box behind each run of code lines.
  for (size_t i = 0; i < lines_.size();) {
    if (lines_[i].kind != kCodeLine) {
      ++i;
      continue;
    }
    const int16_t boxTop = y + lines_[i].y - kCodePad;
    int16_t boxBottom = boxTop;
    while (i < lines_.size() && lines_[i].kind == kCodeLine) {
      boxBottom = y + lines_[i].y + lines_[i].height + kCodePad;
      ++i;
    }
    if (boxTop >= clipBottom) break;
    if (boxBottom > clipTop) {
      canvas.fillSmoothRoundRect(x, boxTop, width_, boxBottom - boxTop, 7, theme::kCodeBackground);
    }
  }
  for (const Line& line : lines_) {
    const int16_t top = y + line.y;
    if (top + line.height + kCodePad <= clipTop) continue;
    if (top - kCodePad >= clipBottom) break;
    if (line.kind == kCodeLine) {
      continue;
    } else if (line.kind == kQuoteLine) {
      canvas.fillRect(x + 2, top, 2, line.height, theme::kAccentDim);
    } else if (line.kind == kRule) {
      canvas.drawFastHLine(x, top + 4, width_, theme::kBorder);
    }
    for (uint16_t k = 0; k < line.count; ++k) {
      const Fragment& f = fragments_[line.fragment + k];
      if (f.style != kCode) continue;
      const int16_t w = gfx.measure(text_.data() + f.offset, f.length, Font::kMono);
      canvas.fillSmoothRoundRect(x + line.indent + f.x - 2, top + 1, w + 4, line.height - 3, 3,
                                 theme::kCodeBackground);
    }
  }
  // Pass 2: text.
  for (const Line& line : lines_) {
    const int16_t top = y + line.y;
    if (top + line.height <= clipTop) continue;
    if (top >= clipBottom) break;
    const int16_t origin = x + line.indent + (line.kind == kCodeLine ? kCodeInset : 0);
    for (uint16_t k = 0; k < line.count; ++k) {
      const Fragment& f = fragments_[line.fragment + k];
      const Font font = fontFor(f.style);
      const int16_t room = line.height - (line.kind == kCodeLine || line.kind == kTableLine ? 1 : kLeading);
      const int16_t dy = max<int16_t>(0, (room - gfx.height(font)) / 2);
      gfx.textN(text_.data() + f.offset, f.length, origin + f.x, top + dy, font,
                colorFor(f.style, line.kind == kQuoteLine && f.style == kPlain ? theme::kTextMuted : textColor));
    }
  }
}
