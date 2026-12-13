#pragma once

#include <functional>

#include "ai/CodeBlocks.h"
#include "core/Psram.h"
#include "core/Services.h"
#include "script/ScriptRunner.h"
#include "ui/FilePicker.h"
#include "ui/Keyboard.h"

// What can be done with a code block from an AI reply, shared by the
// terminal and the chat: save it on the MicroSD (name, then folder), open it
// in the editor (saved first in the block's default folder) or copy it to
// the internal clipboard.  Files are never overwritten: a name already in
// use gets a " (2)" suffix.
class CodeActions {
 public:
  using Saved = std::function<void(const PString& path)>;

  void attach(Services& services) { services_ = &services; }

  // Opens the name keyboard, then the folder picker.  `number` names an
  // unnamed block ("codigo-<number>.py").
  void save(const CodeBlock& block, size_t number, Saved saved = nullptr);
  // Saves in the default folder under the suggested name and opens the editor.
  bool edit(const CodeBlock& block, size_t number);
  void copy(const CodeBlock& block);
  // Python or JavaScript block (by fence tag or file name).
  static bool runnable(const CodeBlock& block, ScriptRunner::Lang& lang);
  // Opens the run confirmation screen for the block (marked as AI code).
  bool run(const CodeBlock& block, size_t number);

  // Writes `block` into `directory/name` (unique).  Returns the path or "".
  PString write(const CodeBlock& block, const char* directory, const char* name);

 private:
  void toast(const char* text, uint16_t color);

  Services* services_{nullptr};
  Keyboard keyboard_;
  FilePicker picker_;
  CodeBlock pending_;
  PString pendingName_;
  Saved saved_{};
};
