#pragma once

#include <Arduino.h>

#include "core/Psram.h"

// Parsing helpers of the terminal's command interpreter.  Pure logic, tested
// on the host.
namespace cmdline {

// Splits `line` in place into at most `maxArgs` arguments.  Double or single
// quotes group words; inside double quotes \" and \\ escape.  Returns the
// number of arguments, or -1 on an unterminated quote.
int tokenize(char* line, char* argv[], int maxArgs);

// The raw text after the first `words` words of `line`, trimmed ("ai explique
// isto" with words = 1 → "explique isto").  Quotes are kept as typed.
const char* rest(const char* line, int words);

// Resolves `arg` against the working directory: absolute paths stay, "~" is
// /T-EMBED-AI, "." and ".." are folded, repeated slashes collapse.  The root
// is "/"; other results have no trailing slash.  ".." above the root stays
// at the root.
PString resolve(const char* cwd, const char* arg);

// "/T-EMBED-AI/SCRIPTS" → "~/SCRIPTS" for the prompt.
PString pretty(const char* path);

// Human-readable size: "512 B", "3,4 KB", "12 MB".
void formatSize(uint64_t bytes, char* out, size_t size);

}  // namespace cmdline
