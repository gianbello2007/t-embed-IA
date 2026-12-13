#include "ui/CodeStyle.h"

#include "ai/CodeBlocks.h"
#include "ui/Gfx.h"
#include "ui/Theme.h"

namespace codestyle {

uint16_t color(syntax::Kind kind) {
  switch (kind) {
    case syntax::Kind::kKeyword:
    case syntax::Kind::kHeading:
      return theme::kAccent;
    case syntax::Kind::kType:
    case syntax::Kind::kTag:
      return theme::kInfo;
    case syntax::Kind::kString:
      return theme::kGood;
    case syntax::Kind::kNumber:
      return theme::kWarning;
    case syntax::Kind::kComment:
      return theme::rgb(0x78, 0x78, 0x84);
    case syntax::Kind::kPunct:
      return theme::kTextMuted;
    default:
      return theme::kText;
  }
}

void expandTabs(const PString& in, PString& out) {
  out.clear();
  size_t column = 0;
  for (char c : in) {
    if (c == '\t') {
      const size_t spaces = 4 - column % 4;
      out.append(spaces, ' ');
      column += spaces;
    } else {
      out += c;
      if ((static_cast<uint8_t>(c) & 0xC0) != 0x80) ++column;
    }
  }
}

size_t advanceColumns(const PString& text, size_t from, size_t columns) {
  size_t i = from;
  while (i < text.size() && columns > 0) {
    i += utf8::length(static_cast<uint8_t>(text[i]));
    --columns;
  }
  return i > text.size() ? text.size() : i;
}

syntax::Lang langFor(const char* language) {
  char probe[24];
  snprintf(probe, sizeof(probe), "x.%s", codeblocks::extensionFor(language));
  return syntax::forPath(probe);
}

}  // namespace codestyle
