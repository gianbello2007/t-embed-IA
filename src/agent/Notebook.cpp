#include "agent/Notebook.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

namespace agent {
namespace {
// `text` in one line, without spaces at the ends, up to `limit` bytes.
PString oneLine(const char* text, size_t limit) {
  PString out;
  for (const char* c = text; *c != '\0'; ++c) {
    const bool space = static_cast<uint8_t>(*c) <= ' ';
    if (space && (out.empty() || out.back() == ' ')) continue;
    out += space ? ' ' : *c;
  }
  if (out.size() > limit) out.resize(wholeText(out.data(), limit));
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

bool contains(const char* text, size_t length, const char* piece) {
  const size_t size = strlen(piece);
  for (size_t i = 0; size <= length && i <= length - size; ++i) {
    if (strncasecmp(text + i, piece, size) == 0) return true;
  }
  return false;
}

// True when `path` is `folder` or lies inside it.  FAT ignores the case.
bool inside(const char* path, const char* folder) {
  const size_t length = strlen(folder);
  return strncasecmp(path, folder, length) == 0 && (path[length] == '\0' || path[length] == '/');
}
}  // namespace

NoteResult addNote(PString& notes, const char* fact) {
  const PString line = oneLine(fact, kMaxNoteBytes);
  if (line.empty()) return NoteResult::kEmpty;
  for (size_t at = 0; at < notes.size();) {
    size_t end = notes.find('\n', at);
    if (end == PString::npos) end = notes.size();
    if (end - at == line.size() && strncasecmp(notes.data() + at, line.data(), line.size()) == 0) {
      return NoteResult::kKnown;
    }
    at = end + 1;
  }
  if (notes.size() + line.size() + 2 > kMaxNotesBytes) return NoteResult::kFull;
  if (!notes.empty() && notes.back() != '\n') notes += '\n';
  notes += line;
  notes += '\n';
  return NoteResult::kAdded;
}

size_t forgetNotes(PString& notes, const char* piece) {
  const PString wanted = oneLine(piece, kMaxNoteBytes);
  if (wanted.empty()) return 0;
  const bool all = wanted == "*";
  PString kept;
  size_t gone = 0;
  for (size_t at = 0; at < notes.size();) {
    size_t end = notes.find('\n', at);
    if (end == PString::npos) end = notes.size();
    if (end > at) {
      if (all || contains(notes.data() + at, end - at, wanted.c_str())) {
        ++gone;
      } else {
        kept.append(notes, at, end - at);
        kept += '\n';
      }
    }
    at = end + 1;
  }
  notes = kept;
  return gone;
}

PathAccess pathAccess(const char* path) {
  if (path[0] != '/') return PathAccess::kDenied;
  for (const char* c = path; *c != '\0'; ++c) {
    const bool ends = c[1] == '/' || c[1] == '\0';
    // The FAT drops dots and spaces at the end of a name and also finds a
    // folder by its short name (T-EMBE~1): both would go around the list.
    if ((*c == '.' || *c == ' ') && ends) return PathAccess::kDenied;
    if (*c == '~' && isdigit(static_cast<uint8_t>(c[1])) != 0) return PathAccess::kDenied;
    if (static_cast<uint8_t>(*c) < ' ' || *c == '\\') return PathAccess::kDenied;
  }
  static const char* const kHidden[] = {"/T-EMBED-AI/CONFIG", "/T-EMBED-AI/CHATS", "/T-EMBED-AI/TEMP"};
  for (const char* folder : kHidden) {
    if (inside(path, folder)) return PathAccess::kDenied;
  }
  if (inside(path, "/T-EMBED-AI/LOGS")) return PathAccess::kReadOnly;
  return PathAccess::kOpen;
}

bool looksLikeText(const char* data, size_t length) {
  size_t odd = 0;
  for (size_t i = 0; i < length; ++i) {
    const uint8_t c = static_cast<uint8_t>(data[i]);
    if (c == 0) return false;
    if (c < ' ' && c != '\n' && c != '\r' && c != '\t' && c != 0x1B && c != '\f') ++odd;
  }
  return odd * 50 <= length;
}

size_t wholeText(const char* data, size_t length) {
  size_t lead = length;
  while (lead > 0 && length - lead < 4 && (static_cast<uint8_t>(data[lead - 1]) & 0xC0) == 0x80) --lead;
  if (lead == 0) return length;
  const uint8_t first = static_cast<uint8_t>(data[lead - 1]);
  const size_t need = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 1;
  return length - (lead - 1) < need ? lead - 1 : length;
}

}  // namespace agent
