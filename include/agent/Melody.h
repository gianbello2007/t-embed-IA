#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Psram.h"

// Short melodies the AI can play on the board: "C4:200 E4:200 G4:400 -:100".
// Each note is a letter A..G (or DO RE MI FA SOL LA SI), an optional # or b,
// an octave 2..7 and, after a colon, how long it lasts in milliseconds; "-"
// is a silence.  Pure logic, tested on the host.
namespace agent {

struct Note {
  uint16_t hz{0};  // 0: silence
  uint16_t ms{0};
};

constexpr size_t kMaxNotes = 128;
constexpr uint32_t kMaxMelodyMs = 20000;

// False when a note cannot be read; `bad` receives it.
bool parseMelody(const char* text, PVector<Note>& out, PString& bad);
// Ready-made signals: "aviso", "sucesso", "erro", "alarme"; null for others.
const char* melodyFor(const char* name);
uint32_t melodyMs(const PVector<Note>& notes);
// 16-bit mono PCM of the melody.
void renderMelody(const PVector<Note>& notes, uint32_t sampleRate, PVector<int16_t>& out);

}  // namespace agent
