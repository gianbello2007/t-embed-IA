#pragma once

#include <Arduino.h>

#include "core/Psram.h"

// Fenced code blocks inside an AI reply (``` or ~~~, three or more), with
// the language and an optional file name from the opening line:
//
//   ```python ola.py        ```js title=app.js        ```cpp file:"main.cpp"
//
// Pure logic, shared by the terminal and the chat, tested on the host.
struct CodeBlock {
  PString lang;      // lower case, "" when the fence has none
  PString filename;  // from the info string, "" when absent or unsafe
  PString code;      // without the fences; ends with '\n' unless empty
  uint32_t lines{0};
  bool closed{true};  // false when the reply ended inside the block
};

namespace codeblocks {

// Appends every block of `text` to `out`.  Returns the number added.
size_t extract(const char* text, size_t length, PVector<CodeBlock>& out);

// Canonical language name for a fence tag or extension ("py" → "python").
const char* canonical(const char* lang);
// File extension (without the dot) for a language; "txt" when unknown.
const char* extensionFor(const char* lang);
// Default MicroSD folder for a language (scripts by language, Markdown and
// text in DOCUMENTS, everything else in PROJECTS).
const char* folderFor(const char* lang);
// The block's file name, or "codigo-<number>.<ext>".
PString suggestedName(const CodeBlock& block, size_t number);

}  // namespace codeblocks
