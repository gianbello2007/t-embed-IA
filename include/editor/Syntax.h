#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/Psram.h"

// Simplified, line-by-line syntax highlighting for the editor.  Each line is
// coloured on its own: constructs that span lines (block comments, Python
// triple-quoted strings) are only recognised on the lines where they start
// or, for C-style block comments, on lines that begin with "*".
namespace syntax {

enum class Lang : uint8_t { kPlain, kPython, kJavaScript, kCpp, kJson, kMarkdown, kMarkup, kIni };
enum class Kind : uint8_t { kText, kKeyword, kType, kString, kNumber, kComment, kTag, kHeading, kPunct };

struct Span {
  uint16_t start;
  uint16_t length;
  Kind kind;
};

Lang forPath(const char* path);
const char* label(Lang lang);  // "PY", "JS", "C++"…
// Appends the spans of `text` (whole line) to `out`, in order, covering it.
void highlight(Lang lang, const char* text, size_t length, PVector<Span>& out);

}  // namespace syntax
