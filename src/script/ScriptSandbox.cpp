#include "script/ScriptSandbox.h"

#include <string.h>

#include "script/ScriptApi.h"
#include "services/Paths.h"

namespace {
constexpr const char* kSystemFolders[] = {
    "/T-EMBED-AI/CONFIG",
    "/T-EMBED-AI/TEMP",
    "/T-EMBED-AI/ASSETS",
};
}  // namespace

bool ScriptSandbox::usableFolder(const char* folder) {
  if (folder == nullptr || folder[0] != '/' || folder[1] == '\0') return false;
  if (strcmp(folder, "/T-EMBED-AI") == 0) return false;
  for (const char* system : kSystemFolders) {
    if (paths::within(folder, system)) return false;
  }
  return true;
}

void ScriptSandbox::configure(const char* scriptFolder, const char* languageFolder, Files files) {
  PString folder;
  if (scriptFolder != nullptr && normalize("/", scriptFolder, folder) && usableFolder(folder.c_str())) {
    root_ = folder;
  } else {
    root_.assign(languageFolder);
  }
  files_ = files;
}

bool ScriptSandbox::normalize(const char* base, const char* path, PString& out) {
  if (path == nullptr || path[0] == '\0') return false;
  PString joined;
  if (path[0] == '/') {
    joined.assign(path);
  } else {
    joined.assign(base != nullptr ? base : "/");
    joined += '/';
    joined += path;
  }
  // Rebuild component by component.
  PString result;
  size_t i = 0;
  const size_t n = joined.size();
  while (i < n) {
    while (i < n && joined[i] == '/') ++i;
    size_t j = i;
    while (j < n && joined[j] != '/') ++j;
    const size_t len = j - i;
    if (len == 0) break;
    if (len == 1 && joined[i] == '.') {
      // stay
    } else if (len == 2 && joined[i] == '.' && joined[i + 1] == '.') {
      if (result.empty()) return false;  // above the card root
      result.erase(result.rfind('/'));
    } else {
      result += '/';
      result.append(joined, i, len);
    }
    i = j;
  }
  out = result.empty() ? PString("/") : result;
  return true;
}

int ScriptSandbox::resolveInside(const char* path, PString& out) const {
  if (path == nullptr || path[0] == '\0') return SCRIPT_FS_INVALID;
  PString full;
  if (!normalize(root_.c_str(), path, full)) return SCRIPT_FS_DENIED;
  if (!paths::within(full.c_str(), root_.c_str())) return SCRIPT_FS_DENIED;
  // Every name below the root must be a valid FAT name.
  const char* rest = full.c_str() + root_.size();
  PString name;
  while (*rest != '\0') {
    while (*rest == '/') ++rest;
    const char* end = strchr(rest, '/');
    const size_t len = end != nullptr ? static_cast<size_t>(end - rest) : strlen(rest);
    if (len == 0) break;
    name.assign(rest, len);
    if (!paths::validName(name.c_str())) return SCRIPT_FS_INVALID;
    rest += len;
  }
  out = full;
  return SCRIPT_FS_OK;
}

int ScriptSandbox::resolve(const char* path, bool write, PString& out) const {
  const int rc = resolveInside(path, out);
  if (rc != SCRIPT_FS_OK) return rc;
  if (write) {
    if (files_ != Files::kReadWrite) return SCRIPT_FS_DENIED;
    if (out == root_) return SCRIPT_FS_DENIED;  // the folder itself
  } else if (files_ == Files::kNone) {
    return SCRIPT_FS_DENIED;
  }
  return SCRIPT_FS_OK;
}

int ScriptSandbox::resolveImport(const char* path, PString& out) const {
  return resolveInside(path, out);
}
