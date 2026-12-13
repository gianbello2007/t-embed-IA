#include "terminal/CommandLine.h"

#include <string.h>

namespace cmdline {

namespace {
constexpr const char* kHome = "/T-EMBED-AI";

bool isSpace(char c) { return c == ' ' || c == '\t'; }
}  // namespace

int tokenize(char* line, char* argv[], int maxArgs) {
  int argc = 0;
  char* read = line;
  while (*read != '\0') {
    while (isSpace(*read)) ++read;
    if (*read == '\0') break;
    if (argc >= maxArgs) return argc;
    char* write = read;
    argv[argc++] = write;
    // A word may mix quoted and plain parts: a"b c"d → ab cd.
    while (*read != '\0' && !isSpace(*read)) {
      if (*read == '"' || *read == '\'') {
        const char quote = *read++;
        while (*read != quote) {
          if (*read == '\0') return -1;
          if (quote == '"' && *read == '\\' && (read[1] == '"' || read[1] == '\\')) ++read;
          *write++ = *read++;
        }
        ++read;  // closing quote
      } else {
        *write++ = *read++;
      }
    }
    const bool atEnd = *read == '\0';
    *write = '\0';
    if (!atEnd) ++read;
  }
  return argc;
}

const char* rest(const char* line, int words) {
  const char* p = line;
  while (isSpace(*p)) ++p;
  for (int i = 0; i < words && *p != '\0'; ++i) {
    while (*p != '\0' && !isSpace(*p)) ++p;
    while (isSpace(*p)) ++p;
  }
  return p;
}

PString resolve(const char* cwd, const char* arg) {
  PString joined;
  if (arg == nullptr || *arg == '\0') {
    joined = cwd;
  } else if (arg[0] == '/') {
    joined = arg;
  } else if (arg[0] == '~' && (arg[1] == '\0' || arg[1] == '/')) {
    joined = kHome;
    joined += arg + 1;
  } else {
    joined = cwd;
    joined += '/';
    joined += arg;
  }

  // Fold the segments.
  PVector<PString> parts;
  size_t i = 0;
  while (i < joined.size()) {
    while (i < joined.size() && joined[i] == '/') ++i;
    const size_t start = i;
    while (i < joined.size() && joined[i] != '/') ++i;
    if (i == start) continue;
    PString part = joined.substr(start, i - start);
    if (part == ".") continue;
    if (part == "..") {
      if (!parts.empty()) parts.pop_back();
      continue;
    }
    parts.push_back(std::move(part));
  }
  if (parts.empty()) return PString("/");
  PString out;
  for (const PString& part : parts) {
    out += '/';
    out += part;
  }
  return out;
}

PString pretty(const char* path) {
  const size_t homeLength = strlen(kHome);
  if (strncmp(path, kHome, homeLength) == 0 && (path[homeLength] == '\0' || path[homeLength] == '/')) {
    PString out("~");
    out += path + homeLength;
    return out;
  }
  return PString(path);
}

void formatSize(uint64_t bytes, char* out, size_t size) {
  if (bytes < 1024) {
    snprintf(out, size, "%u B", static_cast<unsigned>(bytes));
    return;
  }
  static const char* const kUnits[] = {"KB", "MB", "GB", "TB"};
  double value = static_cast<double>(bytes) / 1024.0;
  uint8_t unit = 0;
  while (value >= 1024.0 && unit < 3) {
    value /= 1024.0;
    ++unit;
  }
  if (value < 10.0) {
    // One decimal with a comma, as written in Portuguese.
    const unsigned tenths = static_cast<unsigned>(value * 10.0 + 0.5);
    if (tenths < 100) {
      snprintf(out, size, "%u,%u %s", tenths / 10, tenths % 10, kUnits[unit]);
      return;
    }
  }
  snprintf(out, size, "%u %s", static_cast<unsigned>(value + 0.5), kUnits[unit]);
}

}  // namespace cmdline
