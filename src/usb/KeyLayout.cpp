#include "usb/KeyLayout.h"

#include <string.h>

namespace hid {

namespace {

enum Accent : uint8_t { kAcute, kGrave, kCircumflex, kTilde, kDiaeresis };

struct Composed {
  uint16_t codepoint;
  char base;
  Accent accent;
};

// Precomposed Latin letters typed as dead key + base letter.
constexpr Composed kComposed[] = {
    {0x00E1, 'a', kAcute},      {0x00E9, 'e', kAcute},      {0x00ED, 'i', kAcute},
    {0x00F3, 'o', kAcute},      {0x00FA, 'u', kAcute},      {0x00FD, 'y', kAcute},
    {0x00C1, 'A', kAcute},      {0x00C9, 'E', kAcute},      {0x00CD, 'I', kAcute},
    {0x00D3, 'O', kAcute},      {0x00DA, 'U', kAcute},      {0x00DD, 'Y', kAcute},
    {0x00E0, 'a', kGrave},      {0x00E8, 'e', kGrave},      {0x00EC, 'i', kGrave},
    {0x00F2, 'o', kGrave},      {0x00F9, 'u', kGrave},      {0x00C0, 'A', kGrave},
    {0x00C8, 'E', kGrave},      {0x00CC, 'I', kGrave},      {0x00D2, 'O', kGrave},
    {0x00D9, 'U', kGrave},      {0x00E2, 'a', kCircumflex}, {0x00EA, 'e', kCircumflex},
    {0x00EE, 'i', kCircumflex}, {0x00F4, 'o', kCircumflex}, {0x00FB, 'u', kCircumflex},
    {0x00C2, 'A', kCircumflex}, {0x00CA, 'E', kCircumflex}, {0x00CE, 'I', kCircumflex},
    {0x00D4, 'O', kCircumflex}, {0x00DB, 'U', kCircumflex}, {0x00E3, 'a', kTilde},
    {0x00F5, 'o', kTilde},      {0x00F1, 'n', kTilde},      {0x00C3, 'A', kTilde},
    {0x00D5, 'O', kTilde},      {0x00D1, 'N', kTilde},      {0x00E4, 'a', kDiaeresis},
    {0x00EB, 'e', kDiaeresis},  {0x00EF, 'i', kDiaeresis},  {0x00F6, 'o', kDiaeresis},
    {0x00FC, 'u', kDiaeresis},  {0x00FF, 'y', kDiaeresis},  {0x00C4, 'A', kDiaeresis},
    {0x00CB, 'E', kDiaeresis},  {0x00CF, 'I', kDiaeresis},  {0x00D6, 'O', kDiaeresis},
    {0x00DC, 'U', kDiaeresis},
};

struct Extra {
  uint16_t codepoint;
  Stroke stroke;
};

// AltGr characters that both Windows and Linux place on the same keys.
constexpr Extra kAbntExtra[] = {
    {0x00B9, {kAltGr, 0x1E}}, {0x00B2, {kAltGr, 0x1F}}, {0x00B3, {kAltGr, 0x20}},
    {0x00A3, {kAltGr, 0x21}}, {0x00A2, {kAltGr, 0x22}}, {0x00AC, {kAltGr, 0x23}},
    {0x00A7, {kAltGr, 0x2E}}, {0x00AA, {kAltGr, 0x30}}, {0x00BA, {kAltGr, 0x32}},
};
constexpr Extra kUsIntlExtra[] = {
    {0x00A1, {kAltGr, 0x1E}}, {0x00B2, {kAltGr, 0x1F}}, {0x00B3, {kAltGr, 0x20}},
    {0x20AC, {kAltGr, 0x22}}, {0x00BF, {kAltGr, 0x38}}, {0x00DF, {kAltGr, 0x16}},
    {0x00E7, {kAltGr, 0x36}}, {0x00C7, {kAltGr | kShift, 0x36}},
};

bool letterOrDigit(char c, Stroke& out) {
  if (c >= 'a' && c <= 'z') {
    out = {0, static_cast<uint8_t>(0x04 + (c - 'a'))};
    return true;
  }
  if (c >= 'A' && c <= 'Z') {
    out = {kShift, static_cast<uint8_t>(0x04 + (c - 'A'))};
    return true;
  }
  if (c >= '1' && c <= '9') {
    out = {0, static_cast<uint8_t>(0x1E + (c - '1'))};
    return true;
  }
  if (c == '0') {
    out = {0, 0x27};
    return true;
  }
  if (c == ' ') {
    out = {0, kKeySpace};
    return true;
  }
  return false;
}

// US positions (also the base of US-International).
bool usAscii(char c, Stroke& out) {
  if (letterOrDigit(c, out)) return true;
  static const char kShiftedDigits[] = "!@#$%^&*()";
  const char* digit = strchr(kShiftedDigits, c);
  if (digit != nullptr && c != '\0') {
    const int index = static_cast<int>(digit - kShiftedDigits);
    out = {kShift, static_cast<uint8_t>(index == 9 ? 0x27 : 0x1E + index)};
    return true;
  }
  struct Pair {
    char plain;
    char shifted;
    uint8_t key;
  };
  static const Pair kPairs[] = {{'-', '_', 0x2D}, {'=', '+', 0x2E}, {'[', '{', 0x2F}, {']', '}', 0x30},
                                {'\\', '|', 0x31}, {';', ':', 0x33}, {'\'', '"', 0x34}, {'`', '~', 0x35},
                                {',', '<', 0x36},  {'.', '>', 0x37}, {'/', '?', 0x38}};
  for (const Pair& pair : kPairs) {
    if (c == pair.plain) {
      out = {0, pair.key};
      return true;
    }
    if (c == pair.shifted) {
      out = {kShift, pair.key};
      return true;
    }
  }
  return false;
}

// Brazilian ABNT2 positions.
bool abntAscii(char c, Stroke& out) {
  if (letterOrDigit(c, out)) return true;
  struct Entry {
    char c;
    uint8_t modifiers;
    uint8_t key;
  };
  static const Entry kEntries[] = {
      {'!', kShift, 0x1E}, {'@', kShift, 0x1F}, {'#', kShift, 0x20}, {'$', kShift, 0x21},
      {'%', kShift, 0x22}, {'&', kShift, 0x24}, {'*', kShift, 0x25}, {'(', kShift, 0x26},
      {')', kShift, 0x27}, {'-', 0, 0x2D},      {'_', kShift, 0x2D}, {'=', 0, 0x2E},
      {'+', kShift, 0x2E}, {'[', 0, 0x30},      {'{', kShift, 0x30}, {']', 0, 0x32},
      {'}', kShift, 0x32}, {'\'', 0, 0x35},     {'"', kShift, 0x35}, {',', 0, 0x36},
      {'<', kShift, 0x36}, {'.', 0, 0x37},      {'>', kShift, 0x37}, {';', 0, 0x38},
      {':', kShift, 0x38}, {'\\', 0, 0x64},     {'|', kShift, 0x64},
      {'/', 0, 0x54},  // keypad '/': the same character whatever the layout
      {'?', kShift, 0x87},
  };
  for (const Entry& entry : kEntries) {
    if (entry.c == c) {
      out = {entry.modifiers, entry.key};
      return true;
    }
  }
  return false;
}

bool deadKey(Layout layout, Accent accent, Stroke& out) {
  if (layout == Layout::kAbnt2) {
    switch (accent) {
      case kAcute: out = {0, 0x2F}; return true;
      case kGrave: out = {kShift, 0x2F}; return true;
      case kCircumflex: out = {kShift, 0x34}; return true;
      case kTilde: out = {0, 0x34}; return true;
      case kDiaeresis: out = {kShift, 0x23}; return true;
    }
  } else if (layout == Layout::kUsInternational) {
    switch (accent) {
      case kAcute: out = {0, 0x34}; return true;
      case kGrave: out = {0, 0x35}; return true;
      case kCircumflex: out = {kShift, 0x23}; return true;
      case kTilde: out = {kShift, 0x35}; return true;
      case kDiaeresis: out = {kShift, 0x34}; return true;
    }
  }
  return false;
}

// The character a dead key produces when followed by space, if the layout
// has that dead key.
bool spacingAccent(uint32_t codepoint, Layout layout, Accent& accent) {
  if (layout == Layout::kUsInternational) {
    switch (codepoint) {
      case '\'': accent = kAcute; return true;
      case '`': accent = kGrave; return true;
      case '^': accent = kCircumflex; return true;
      case '~': accent = kTilde; return true;
      case '"': accent = kDiaeresis; return true;
      default: return false;
    }
  }
  if (layout == Layout::kAbnt2) {
    switch (codepoint) {
      case 0x00B4: accent = kAcute; return true;  // ´
      case '`': accent = kGrave; return true;
      case '^': accent = kCircumflex; return true;
      case '~': accent = kTilde; return true;
      case 0x00A8: accent = kDiaeresis; return true;  // ¨
      default: return false;
    }
  }
  return false;
}

uint32_t decode(const char* text, size_t length, size_t& i) {
  const uint8_t lead = static_cast<uint8_t>(text[i]);
  size_t extra = 0;
  uint32_t value = lead;
  if (lead < 0x80) {
    ++i;
    return lead;
  } else if ((lead & 0xE0) == 0xC0) {
    extra = 1;
    value = lead & 0x1F;
  } else if ((lead & 0xF0) == 0xE0) {
    extra = 2;
    value = lead & 0x0F;
  } else if ((lead & 0xF8) == 0xF0) {
    extra = 3;
    value = lead & 0x07;
  } else {
    ++i;
    return 0xFFFD;
  }
  if (i + extra >= length) {  // truncated sequence
    i = length;
    return 0xFFFD;
  }
  for (size_t k = 1; k <= extra; ++k) {
    const uint8_t next = static_cast<uint8_t>(text[i + k]);
    if ((next & 0xC0) != 0x80) {
      ++i;
      return 0xFFFD;
    }
    value = (value << 6) | (next & 0x3F);
  }
  i += extra + 1;
  return value;
}

void appendUtf8(PString& out, uint32_t codepoint) {
  if (codepoint < 0x80) {
    out += static_cast<char>(codepoint);
  } else if (codepoint < 0x800) {
    out += static_cast<char>(0xC0 | (codepoint >> 6));
    out += static_cast<char>(0x80 | (codepoint & 0x3F));
  } else if (codepoint < 0x10000) {
    out += static_cast<char>(0xE0 | (codepoint >> 12));
    out += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (codepoint & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (codepoint >> 18));
    out += static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (codepoint & 0x3F));
  }
}

}  // namespace

const char* name(Layout layout) {
  switch (layout) {
    case Layout::kAbnt2: return "Português (Brasil ABNT2)";
    case Layout::kUs: return "Inglês (EUA)";
    case Layout::kUsInternational: return "Inglês (EUA internacional)";
  }
  return "?";
}

const char* shortName(Layout layout) {
  switch (layout) {
    case Layout::kAbnt2: return "ABNT2";
    case Layout::kUs: return "US";
    case Layout::kUsInternational: return "US-Intl";
  }
  return "?";
}

size_t strokesFor(Layout layout, uint32_t codepoint, Stroke out[2]) {
  // Typographic forms become their plain equivalents.
  switch (codepoint) {
    case 0x00A0: codepoint = ' '; break;                  // no-break space
    case 0x2018: case 0x2019: codepoint = '\''; break;    // ‘ ’
    case 0x201C: case 0x201D: codepoint = '"'; break;     // “ ”
    case 0x2013: case 0x2014: case 0x2212: codepoint = '-'; break;  // – — −
    default: break;
  }

  Accent accent;
  if (spacingAccent(codepoint, layout, accent)) {
    if (!deadKey(layout, accent, out[0])) return 0;
    out[1] = {0, kKeySpace};
    return 2;
  }

  if (codepoint < 0x80) {
    const char c = static_cast<char>(codepoint);
    const bool ok = layout == Layout::kAbnt2 ? abntAscii(c, out[0]) : usAscii(c, out[0]);
    return ok ? 1 : 0;
  }

  if (layout == Layout::kAbnt2) {
    if (codepoint == 0x00E7) {
      out[0] = {0, 0x33};
      return 1;
    }
    if (codepoint == 0x00C7) {
      out[0] = {kShift, 0x33};
      return 1;
    }
    for (const Extra& extra : kAbntExtra) {
      if (extra.codepoint == codepoint) {
        out[0] = extra.stroke;
        return 1;
      }
    }
  } else if (layout == Layout::kUsInternational) {
    for (const Extra& extra : kUsIntlExtra) {
      if (extra.codepoint == codepoint) {
        out[0] = extra.stroke;
        return 1;
      }
    }
  }

  if (layout != Layout::kUs) {
    for (const Composed& composed : kComposed) {
      if (composed.codepoint != codepoint) continue;
      if (!deadKey(layout, composed.accent, out[0])) return 0;
      // The base letter goes through the ASCII table of the same layout.
      const bool ok = layout == Layout::kAbnt2 ? abntAscii(composed.base, out[1]) : usAscii(composed.base, out[1]);
      return ok ? 2 : 0;
    }
  }
  return 0;
}

Conversion convert(Layout layout, const char* text, size_t length, PVector<Stroke>& out, const Options& options) {
  Conversion result;
  bool lineStart = true;
  PVector<uint32_t> seen;
  size_t i = 0;
  while (i < length) {
    const uint32_t codepoint = decode(text, length, i);
    if (codepoint == '\r') continue;
    if (codepoint == '\n') {
      ++result.characters;
      ++result.typed;
      ++result.lines;
      out.push_back({0, kKeyEnter});
      lineStart = true;
      continue;
    }
    if (options.stripIndent && lineStart && (codepoint == ' ' || codepoint == '\t')) continue;
    lineStart = false;
    ++result.characters;
    if (codepoint == '\t') {
      if (options.tabsAsSpaces) {
        for (int k = 0; k < 4; ++k) out.push_back({0, kKeySpace});
      } else {
        out.push_back({0, kKeyTab});
      }
      ++result.typed;
      continue;
    }
    if (codepoint == 0x2026) {  // … → ...
      Stroke dot[2];
      if (strokesFor(layout, '.', dot) == 1) {
        for (int k = 0; k < 3; ++k) out.push_back(dot[0]);
        ++result.typed;
        continue;
      }
    }
    Stroke strokes[2];
    const size_t count = strokesFor(layout, codepoint, strokes);
    if (count == 0) {
      ++result.unsupported;
      bool known = false;
      for (uint32_t value : seen) {
        if (value == codepoint) known = true;
      }
      if (!known && seen.size() < 8) {
        seen.push_back(codepoint);
        appendUtf8(result.sample, codepoint);
      }
      continue;
    }
    for (size_t k = 0; k < count; ++k) out.push_back(strokes[k]);
    ++result.typed;
  }
  return result;
}

}  // namespace hid
