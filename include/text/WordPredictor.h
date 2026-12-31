#pragma once

#include <stddef.h>
#include <stdint.h>

// Portuguese prediction for the encoder keyboard (pure logic, no Arduino;
// tested on the computer by tests/host/test_keyboard.cpp).
//
// Given the letters typed so far it answers two questions: which letters are
// likely next, and which words may be meant.  The answers come from a word
// list in flash (data/words/pt.bin, built by tools/gen_words.py), nothing is
// sent anywhere and nothing typed is kept.
//
// Accents are optional while typing: "voce" finds "você".
class WordPredictor {
 public:
  static constexpr uint8_t kMaxWords = 3;
  static constexpr uint8_t kWordBytes = 28;  // the longest word fits, with its NUL
  static constexpr uint8_t kLetters = 26;

  struct Prediction {
    // Best first.  Lower case, with accents.
    char words[kMaxWords][kWordBytes];
    uint8_t wordCount;
    // The word may end here: 0..1.
    float end;
    // Likelihood of each letter a..z as the next one: 0..1.
    float letters[kLetters];
  };

  // `data` stays in use (flash).  False when it is not a word list.
  bool begin(const uint8_t* data, size_t size);
  bool ready() const { return words_ != nullptr; }

  // `typed`: the word before the cursor, possibly empty, any case.
  void predict(const char* typed, size_t length, Prediction& out) const;

  // The spelling with accents of a word typed without them ("nao" -> "não"),
  // in lower case.  False when the word is right as typed, or unknown.
  bool accented(const char* typed, size_t length, char* out, size_t outSize) const;

  // Letter a..z behind a character ("Ã" -> 'a'), or 0 when it is not one.
  static char fold(uint32_t codepoint);
  // Bytes of the letters that end `text` (the word being typed).
  static size_t wordLength(const char* text, size_t length);

 private:
  struct Entry {
    const char* text;
    uint8_t length;
    uint8_t cost;
  };
  static constexpr uint8_t kMaxLetters = 24;
  // Folds up to kMaxLetters letters; returns how many, or 0xFF if too long.
  static uint8_t foldWord(const char* text, size_t length, char* out);
  const uint8_t* read(const uint8_t* at, Entry& out) const;
  // First entry not before `key` (folded order); nullptr at the end.
  const uint8_t* find(const char* key, uint8_t length) const;

  const uint8_t* next_{nullptr};     // 27 x 27 x 27 letter model
  const uint8_t* offsets_{nullptr};  // u32 little endian
  const uint8_t* words_{nullptr};
  const uint8_t* end_{nullptr};
  uint32_t blocks_{0};
  float weight_[256];
};
