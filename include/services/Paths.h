#pragma once

#include <stddef.h>

#include "core/Psram.h"

// Path helpers (UTF-8, '/' separated, no trailing slash except the root).
namespace paths {
PString join(const char* directory, const char* name);
PString parent(const char* path);
const char* base(const char* path);
// Extension without the dot, or "" when there is none.
const char* extension(const char* path);
// A FAT-safe file or folder name: 1..96 bytes, no / \ : * ? " < > | and no
// control characters, not "." or "..", no trailing space or dot.
bool validName(const char* name);
// True when `path` is `ancestor` or lies inside it.
bool within(const char* path, const char* ancestor);
}  // namespace paths
