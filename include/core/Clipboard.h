#pragma once

#include "core/Psram.h"

// Internal clipboard shared by the editor, the file manager and the terminal
// (text only; it never leaves the device).
struct Clipboard {
  PString text;
  bool empty() const { return text.empty(); }
  void clear() { text.clear(); }
};
