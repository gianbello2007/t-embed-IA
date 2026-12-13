#pragma once

#include <Arduino.h>

#include "core/Psram.h"
#include "editor/Syntax.h"

// Shared look of source code on screen (editor, code viewer): syntax colours,
// tab expansion and column wrapping for the monospaced font.
namespace codestyle {

uint16_t color(syntax::Kind kind);
// Tabs become spaces (4 columns) for display.
void expandTabs(const PString& in, PString& out);
// Byte offset after `columns` characters (UTF-8) starting at `from`.
size_t advanceColumns(const PString& text, size_t from, size_t columns);
// Highlighting language for a block's language name ("python", "js"…).
syntax::Lang langFor(const char* language);

}  // namespace codestyle
