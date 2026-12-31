#include "agent/Melody.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "lab/AudioTools.h"

namespace agent {
namespace {
constexpr uint16_t kDefaultMs = 250;

struct Signal {
  const char* name;
  const char* notes;
};
const Signal kSignals[] = {
    {"aviso", "E5:120 A5:220"},
    {"sucesso", "C5:110 E5:110 G5:110 C6:260"},
    {"erro", "E4:180 -:40 C4:360"},
    {"alarme", "A5:140 -:60 A5:140 -:60 A5:140 -:300 A5:140 -:60 A5:140 -:60 A5:140 -:300"},
};

char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; }

// Semitones above C of the note at `text`; advances past its name.
int semitone(const char*& text) {
  struct Name {
    const char* text;
    int8_t semitone;
  };
  static const Name kNames[] = {{"SOL", 7}, {"DO", 0}, {"RE", 2}, {"MI", 4}, {"FA", 5}, {"LA", 9}, {"SI", 11},
                                {"C", 0},   {"D", 2},  {"E", 4},  {"F", 5},  {"G", 7},  {"A", 9},  {"B", 11}};
  for (const Name& name : kNames) {
    size_t i = 0;
    while (name.text[i] != '\0' && upper(text[i]) == name.text[i]) ++i;
    if (name.text[i] == '\0') {
      text += i;
      return name.semitone;
    }
  }
  return -100;
}

bool parseNote(const char* text, Note& note) {
  note = Note();
  if (*text == '-') {
    ++text;
  } else {
    int step = semitone(text);
    if (step < 0) return false;
    if (*text == '#') {
      ++step;
      ++text;
    } else if (*text == 'b') {
      --step;
      ++text;
    }
    int octave = 4;
    if (*text >= '0' && *text <= '9') octave = *text++ - '0';
    if (octave < 2 || octave > 7) return false;
    note.hz = static_cast<uint16_t>(lround(440.0 * pow(2.0, (step - 9) / 12.0 + (octave - 4))));
  }
  long ms = kDefaultMs;
  if (*text == ':') {
    char* rest = nullptr;
    ms = strtol(text + 1, &rest, 10);
    if (rest == text + 1) return false;
    text = rest;
  }
  if (*text != '\0' || ms < 10 || ms > 5000) return false;
  note.ms = static_cast<uint16_t>(ms);
  return true;
}
}  // namespace

const char* melodyFor(const char* name) {
  for (const Signal& signal : kSignals) {
    if (strcmp(signal.name, name) == 0) return signal.notes;
  }
  return nullptr;
}

bool parseMelody(const char* text, PVector<Note>& out, PString& bad) {
  out.clear();
  bad.clear();
  while (*text != '\0') {
    const size_t length = strcspn(text, " ,\n\r\t|");
    if (length > 0) {
      const PString written(text, length);
      Note note;
      if (out.size() >= kMaxNotes || !parseNote(written.c_str(), note)) {
        bad = written;
        return false;
      }
      out.push_back(note);
    }
    text += length;
    if (*text != '\0') ++text;
  }
  return !out.empty();
}

uint32_t melodyMs(const PVector<Note>& notes) {
  uint32_t total = 0;
  for (const Note& note : notes) total += note.ms;
  return total;
}

void renderMelody(const PVector<Note>& notes, uint32_t sampleRate, PVector<int16_t>& out) {
  out.clear();
  out.resize(static_cast<size_t>(static_cast<uint64_t>(sampleRate) * melodyMs(notes) / 1000));
  size_t at = 0;
  audio::ToneSynth synth;
  for (const Note& note : notes) {
    const size_t count = static_cast<size_t>(static_cast<uint64_t>(sampleRate) * note.ms / 1000);
    if (at + count > out.size()) break;
    if (note.hz > 0) {
      synth.start(audio::Program::kTone, sampleRate, note.hz, note.ms, 90);
      synth.render(&out[at], count);
    }
    at += count;
  }
}

}  // namespace agent
