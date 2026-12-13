#include "services/Paths.h"

#include <string.h>

namespace paths {

PString join(const char* directory, const char* name) {
  PString out(directory);
  if (out.empty() || out.back() != '/') out += '/';
  out += name;
  return out;
}

PString parent(const char* path) {
  const char* slash = strrchr(path, '/');
  if (slash == nullptr || slash == path) return PString("/");
  return PString(path, static_cast<size_t>(slash - path));
}

const char* base(const char* path) {
  const char* slash = strrchr(path, '/');
  return slash != nullptr ? slash + 1 : path;
}

const char* extension(const char* path) {
  const char* name = base(path);
  const char* dot = strrchr(name, '.');
  if (dot == nullptr || dot == name) return "";
  return dot + 1;
}

bool validName(const char* name) {
  const size_t length = strlen(name);
  if (length == 0 || length > 96) return false;
  if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return false;
  if (name[length - 1] == ' ' || name[length - 1] == '.') return false;
  for (const char* c = name; *c != '\0'; ++c) {
    const uint8_t b = static_cast<uint8_t>(*c);
    if (b < 0x20 || b == 0x7F) return false;
    if (strchr("/\\:*?\"<>|", *c) != nullptr) return false;
  }
  return true;
}

bool within(const char* path, const char* ancestor) {
  const size_t length = strlen(ancestor);
  if (strncmp(path, ancestor, length) != 0) return false;
  if (length == 1 && ancestor[0] == '/') return true;
  return path[length] == '\0' || path[length] == '/';
}

}  // namespace paths
