#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Psram.h"

// What the AI may keep and touch on the MicroSD.  Pure logic, tested on the
// host.
namespace agent {

// The AI's memory about the person: a text with one fact per line, which the
// first message of each conversation takes along.
enum class NoteResult : uint8_t { kAdded, kKnown, kFull, kEmpty };
constexpr size_t kMaxNoteBytes = 300;
constexpr size_t kMaxNotesBytes = 4096;
NoteResult addNote(PString& notes, const char* fact);
// Removes the facts that contain `piece` ("*": all).  Returns how many.
size_t forgetNotes(PString& notes, const char* piece);

// What the AI may do with a path of the card, already normalized
// (ScriptSandbox::normalize).  Settings, saved conversations and temporary
// files are out of its reach, under any name the FAT accepts for them.
enum class PathAccess : uint8_t { kOpen, kReadOnly, kDenied };
PathAccess pathAccess(const char* path);

// False for bytes that are not text (a picture, a program).
bool looksLikeText(const char* data, size_t length);
// Largest prefix of `data` that does not cut a UTF-8 character.
size_t wholeText(const char* data, size_t length);

}  // namespace agent
