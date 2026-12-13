#include "ai/AiProvider.h"

namespace {
struct MimeEntry {
  const char* extension;
  const char* mime;
};

const MimeEntry kMimeTypes[] = {
    {"jpg", "image/jpeg"},  {"jpeg", "image/jpeg"}, {"png", "image/png"},
    {"gif", "image/gif"},   {"webp", "image/webp"}, {"pdf", "application/pdf"},
    {"wav", "audio/wav"},   {"mp3", "audio/mpeg"},  {"txt", "text/plain"},
    {"md", "text/plain"},   {"csv", "text/plain"},  {"json", "text/plain"},
    {"c", "text/plain"},    {"cpp", "text/plain"},  {"h", "text/plain"},
    {"hpp", "text/plain"},  {"ino", "text/plain"},  {"py", "text/plain"},
    {"js", "text/plain"},   {"ts", "text/plain"},   {"html", "text/plain"},
    {"css", "text/plain"},  {"xml", "text/plain"},  {"yaml", "text/plain"},
    {"yml", "text/plain"},  {"log", "text/plain"},  {"ini", "text/plain"},
    {"toml", "text/plain"}, {"sh", "text/plain"},   {"tex", "text/plain"},
};
}  // namespace

const char* mimeForPath(const char* path) {
  const char* dot = strrchr(path, '.');
  if (dot == nullptr || dot[1] == '\0') return nullptr;
  for (const MimeEntry& entry : kMimeTypes) {
    if (strcasecmp(dot + 1, entry.extension) == 0) return entry.mime;
  }
  return nullptr;
}

bool containsIgnoreCase(const char* haystack, const char* needle) {
  const size_t length = strlen(needle);
  if (length == 0) return true;
  for (const char* p = haystack; *p != '\0'; ++p) {
    if (strncasecmp(p, needle, length) == 0) return true;
  }
  return false;
}
