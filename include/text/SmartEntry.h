#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "text/WordPredictor.h"

// Text being written with the encoder: the text, the cursor and what the
// smart keyboard offers next (pure logic, no Arduino; tested on the computer
// by tests/host/test_keyboard.cpp).
//
// The offer is a ring the knob turns through.  Inside a word it starts on the
// likeliest key, with whole words to the left and other letters to the right:
//
//   ... words[1]  words[0]  | top[0]  top[1] ... top[6]  a b c ... z 0 ... 9 ... , . |
//          <- turn left         turn right ->
//
// Between words the 14 letters that start most words are on top in
// alphabetical order, always the same, and it starts in their middle.
//
// The right end meets the left end.  The fixed keys never change places; the
// ones already on top are skipped.
class SmartEntry {
 public:
  enum class Kind : uint8_t {
    kText,   // sentences: capitals, accents and spaces are put in
    kPlain,  // names and searches: predictions only
    kCode,   // commands, code, passwords: exactly what is typed
  };
  static constexpr uint8_t kTop = 7;        // inside a word
  static constexpr uint8_t kTopStart = 14;  // between words
  static constexpr uint8_t kFixedCount = 42;
  static const char kFixed[kFixedCount + 1];
  static constexpr uint8_t kNoKey = 0xFF;

  struct Item {
    bool word;
    uint8_t index;  // word: words[index]; key: position in kFixed, or kNoKey when on top
    char key;       // key: what it types
  };

  void begin(const WordPredictor* predictor, Kind kind, const std::string& initial, size_t maxBytes);
  // Overwrites the text in memory (passwords) and empties it.
  void wipe();

  const std::string& text() const { return text_; }
  // Without the space put in after the last word.
  std::string finished() const;
  size_t cursor() const { return cursor_; }
  Kind kind() const { return kind_; }

  // Everything that changes the text returns false when it does not fit.
  bool insert(const char* literal);  // as it is
  bool typeKey(char key);            // a key of the ring
  bool acceptWord(uint8_t index);
  void backspace();  // right after a word or an accent put in: undoes that
  void deleteWord();
  bool moveCursor(int8_t direction);

  void pressShift();  // next letter, then locked, then off
  bool locked() const { return caps_; }
  void endShift() { shift_ = false; }
  bool upper() const;  // the next letter comes out as a capital

  bool wordStart() const { return wordStart_; }
  uint8_t topCount() const { return topCount_; }
  char top(uint8_t index) const { return top_[index]; }
  bool onTop(char key) const;
  uint8_t wordCount() const { return wordCount_; }
  const char* word(uint8_t index) const { return words_[index]; }
  // Words that do not fit the screen leave the ring.
  void limitWords(uint8_t count) { if (count < wordCount_) wordCount_ = count; }

  uint8_t ringSize() const;
  uint8_t ringStart() const { return start_; }
  Item ringItem(uint8_t position) const;

 private:
  void refresh();
  void changed();
  bool replace(size_t from, const char* with);
  bool fixAccent();
  bool sentenceStart() const;
  void addTop(char key, float score, float* scores, uint8_t limit = kTop);

  const WordPredictor* predictor_{nullptr};
  Kind kind_{Kind::kPlain};
  size_t maxBytes_{0};
  std::string text_;
  size_t cursor_{0};
  bool shift_{false};
  bool caps_{false};
  bool autoSpace_{false};    // the space before the cursor was put in
  bool keepSpelling_{false};  // an accent was undone: leave the word alone
  bool undo_{false};
  std::string undoText_;
  size_t undoCursor_{0};

  char top_[kTopStart];
  uint8_t topCount_{0};
  uint8_t start_{0};
  bool wordStart_{false};
  char words_[WordPredictor::kMaxWords][WordPredictor::kWordBytes];
  uint8_t wordCount_{0};
};
