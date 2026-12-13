#pragma once

#include <stdint.h>

#include "core/Psram.h"

// Decides which MicroSD paths a script may touch.
//
// A script reaches only its own folder and the folders inside it.  Code kept
// at the card root or in a system folder (T-EMBED-AI, CONFIG, TEMP, ASSETS)
// gets its language folder instead, so no script ever sees the settings or
// the whole card.  Reading needs the "read" permission, writing (create,
// append, delete, make folders) needs "read and write"; Python imports may
// read inside the folder whatever the permission, because they are code the
// user chose to run.
class ScriptSandbox {
 public:
  enum class Files : uint8_t { kNone, kRead, kReadWrite };

  void configure(const char* scriptFolder, const char* languageFolder, Files files);
  const PString& root() const { return root_; }
  Files files() const { return files_; }

  // Turns a path written by the script (relative to the root, or absolute)
  // into a card path.  Returns SCRIPT_FS_OK, SCRIPT_FS_DENIED (outside the
  // root, or the permission is missing) or SCRIPT_FS_INVALID (bad name).
  int resolve(const char* path, bool write, PString& out) const;
  // Python imports: read only, inside the root, any permission.
  int resolveImport(const char* path, PString& out) const;

  // Joins `path` to `base` and removes ".", ".." and repeated slashes.
  // False when ".." would climb above the card root or the path is empty.
  static bool normalize(const char* base, const char* path, PString& out);
  // False for the card root and the system folders (see above).
  static bool usableFolder(const char* folder);

 private:
  int resolveInside(const char* path, PString& out) const;

  PString root_;
  Files files_{Files::kNone};
};
