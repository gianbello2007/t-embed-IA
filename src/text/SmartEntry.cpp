#include "text/SmartEntry.h"

#include <string.h>

#include <algorithm>

const char SmartEntry::kFixed[SmartEntry::kFixedCount + 1] = "abcdefghijklmnopqrstuvwxyz0123456789-:!?,.";

namespace {
bool isPunctuation(char c) { return c != '\0' && strchr(".,?!:", c) != nullptr; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

// First letter of a UTF-8 word as a capital, or all of them (Latin-1 only).
void capitalize(char* word, bool all) {
  for (size_t i = 0; word[i] != '\0'; ++i) {
    const uint8_t c = static_cast<uint8_t>(word[i]);
    if (c >= 'a' && c <= 'z') {
      word[i] = static_cast<char>(c - 32);
    } else if (c == 0xC3 && word[i + 1] != '\0') {
      ++i;
      const uint8_t next = static_cast<uint8_t>(word[i]);
      if (next >= 0xA0 && next <= 0xBE && next != 0xB7) word[i] = static_cast<char>(next - 32);
    }
    if (!all) return;
  }
}

bool startsUpper(const char* word, size_t length) {
  if (length == 0) return false;
  const uint8_t c = static_cast<uint8_t>(word[0]);
  if (c >= 'A' && c <= 'Z') return true;
  return c == 0xC3 && length > 1 && static_cast<uint8_t>(word[1]) >= 0x80 && static_cast<uint8_t>(word[1]) <= 0x9E;
}

size_t previous(const std::string& text, size_t at) {
  if (at == 0) return 0;
  do --at;
  while (at > 0 && (static_cast<uint8_t>(text[at]) & 0xC0) == 0x80);
  return at;
}
}  // namespace

void SmartEntry::begin(const WordPredictor* predictor, Kind kind, const std::string& initial, size_t maxBytes) {
  predictor_ = predictor != nullptr && predictor->ready() ? predictor : nullptr;
  kind_ = kind;
  maxBytes_ = maxBytes;
  text_ = initial;
  cursor_ = text_.size();
  shift_ = caps_ = false;
  changed();
  refresh();
}

void SmartEntry::wipe() {
  for (char& c : text_) c = '\0';
  for (char& c : undoText_) c = '\0';
  text_.clear();
  undoText_.clear();
  memset(words_, 0, sizeof(words_));
  cursor_ = 0;
  undo_ = false;
  wordCount_ = topCount_ = 0;
}

std::string SmartEntry::finished() const {
  if (autoSpace_ && cursor_ == text_.size() && !text_.empty() && text_.back() == ' ') {
    return text_.substr(0, text_.size() - 1);
  }
  return text_;
}

void SmartEntry::changed() {
  undo_ = false;
  autoSpace_ = false;
}

bool SmartEntry::replace(size_t from, const char* with) {
  const size_t length = strlen(with);
  if (text_.size() - (cursor_ - from) + length > maxBytes_) return false;
  text_.replace(from, cursor_ - from, with);
  cursor_ = from + length;
  return true;
}

bool SmartEntry::insert(const char* literal) {
  if (!replace(cursor_, literal)) return false;
  changed();
  keepSpelling_ = false;
  refresh();
  return true;
}

bool SmartEntry::sentenceStart() const {
  if (kind_ != Kind::kText) return false;
  size_t at = cursor_;
  while (at > 0 && text_[at - 1] == ' ') --at;
  if (at == 0 || text_[at - 1] == '\n') return true;
  return at < cursor_ && strchr(".?!", text_[at - 1]) != nullptr;
}

bool SmartEntry::upper() const { return caps_ || shift_ != sentenceStart(); }

void SmartEntry::pressShift() {
  if (caps_) {
    caps_ = shift_ = false;
  } else if (shift_) {
    caps_ = true;
    shift_ = false;
  } else {
    shift_ = true;
  }
  refresh();
}

// "nao" becomes "não" when the word ends.  Backspace undoes it.
bool SmartEntry::fixAccent() {
  if (kind_ != Kind::kText || predictor_ == nullptr || keepSpelling_) return false;
  const size_t length = WordPredictor::wordLength(text_.data(), cursor_);
  const size_t from = cursor_ - length;
  char word[WordPredictor::kWordBytes];
  if (length == 0 || !predictor_->accented(text_.data() + from, length, word, sizeof(word))) return false;
  const bool all = length > 1 && startsUpper(text_.data() + from, length) &&
                   startsUpper(text_.data() + cursor_ - 1, 1);
  if (startsUpper(text_.data() + from, length)) capitalize(word, all);
  undoText_ = text_;
  undoCursor_ = cursor_;
  return replace(from, word);
}

bool SmartEntry::typeKey(char key) {
  char typed[3] = {key, '\0', '\0'};
  if (key >= 'a' && key <= 'z') {
    if (upper()) typed[0] = static_cast<char>(key - 32);
    if (!replace(cursor_, typed)) return false;
    shift_ = false;
    changed();
    refresh();
    return true;
  }

  // A key that ends the word.  After a space put in, "." goes before it.
  const std::string before = text_;
  const size_t cursorBefore = cursor_;
  const bool wasAutoSpace = autoSpace_;
  bool fixed = false;
  if (key == ' ' || isPunctuation(key)) fixed = fixAccent();
  bool spaceAfter = false;
  if (isPunctuation(key)) {
    if (wasAutoSpace && cursor_ > 0 && text_[cursor_ - 1] == ' ') {
      text_.erase(cursor_ - 1, 1);
      --cursor_;
    }
    // Not inside numbers: 3.5, 15:30.
    spaceAfter = kind_ == Kind::kText && cursor_ > 0 && !isDigit(text_[cursor_ - 1]);
    if (spaceAfter) typed[1] = ' ';
  }
  if (!replace(cursor_, typed)) {
    text_ = before;
    cursor_ = cursorBefore;
    return false;
  }
  changed();
  undo_ = fixed;
  autoSpace_ = spaceAfter;
  keepSpelling_ = false;
  refresh();
  return true;
}

bool SmartEntry::acceptWord(uint8_t index) {
  if (index >= wordCount_) return false;
  const size_t length = WordPredictor::wordLength(text_.data(), cursor_);
  std::string word(words_[index]);
  if (kind_ == Kind::kText) word += ' ';
  const std::string before = text_;
  const size_t cursorBefore = cursor_;
  if (!replace(cursor_ - length, word.c_str())) return false;
  changed();
  undoText_ = before;
  undoCursor_ = cursorBefore;
  undo_ = true;
  autoSpace_ = kind_ == Kind::kText;
  shift_ = false;
  keepSpelling_ = false;
  refresh();
  return true;
}

void SmartEntry::backspace() {
  if (undo_) {
    text_ = undoText_;
    cursor_ = undoCursor_;
    changed();
    keepSpelling_ = true;
    refresh();
    return;
  }
  if (cursor_ == 0) return;
  const size_t from = previous(text_, cursor_);
  text_.erase(from, cursor_ - from);
  cursor_ = from;
  changed();
  if (WordPredictor::wordLength(text_.data(), cursor_) == 0) keepSpelling_ = false;
  refresh();
}

void SmartEntry::deleteWord() {
  size_t from = cursor_;
  while (from > 0 && strchr(" \n", text_[from - 1]) != nullptr) --from;
  while (from > 0 && strchr(" \n", text_[from - 1]) == nullptr) --from;
  text_.erase(from, cursor_ - from);
  cursor_ = from;
  changed();
  keepSpelling_ = false;
  refresh();
}

bool SmartEntry::moveCursor(int8_t direction) {
  const size_t old = cursor_;
  if (direction < 0) {
    cursor_ = previous(text_, cursor_);
  } else if (cursor_ < text_.size()) {
    do ++cursor_;
    while (cursor_ < text_.size() && (static_cast<uint8_t>(text_[cursor_]) & 0xC0) == 0x80);
  }
  if (cursor_ == old) return false;
  changed();
  keepSpelling_ = false;
  refresh();
  return true;
}

bool SmartEntry::onTop(char key) const {
  for (uint8_t i = 0; i < topCount_; ++i) {
    if (top_[i] == key) return true;
  }
  return false;
}

// Keeps the best ones, in order; equal scores keep the order they came in.
void SmartEntry::addTop(char key, float score, float* scores, uint8_t limit) {
  if (score <= 0) return;
  uint8_t place = topCount_;
  while (place > 0 && score > scores[place - 1]) --place;
  if (place >= limit) return;
  if (topCount_ < limit) ++topCount_;
  for (uint8_t i = topCount_ - 1; i > place; --i) {
    top_[i] = top_[i - 1];
    scores[i] = scores[i - 1];
  }
  top_[place] = key;
  scores[place] = score;
}

void SmartEntry::refresh() {
  topCount_ = 0;
  wordCount_ = 0;
  start_ = 0;
  wordStart_ = false;
  if (kind_ == Kind::kCode) return;  // the grid: nothing to predict

  const size_t length = WordPredictor::wordLength(text_.data(), cursor_);
  const char* typed = text_.data() + cursor_ - length;
  WordPredictor::Prediction p;
  memset(&p, 0, sizeof(p));
  if (predictor_ != nullptr) predictor_->predict(typed, length, p);
  float scores[kTopStart];

  const char last = cursor_ > 0 ? text_[cursor_ - 1] : '\0';
  const bool number = isDigit(last);
  wordStart_ = length == 0 && !number && (last == '\0' || last == ' ' || last == '\n' || kind_ == Kind::kPlain);
  if (wordStart_) {
    for (uint8_t i = 0; i < WordPredictor::kLetters; ++i) {
      addTop(static_cast<char>('a' + i), p.letters[i], scores, kTopStart);
    }
    std::sort(top_, top_ + topCount_);
    start_ = topCount_ / 2;
    return;
  }

  if (length > 0) {
    // How often a word ends in each of these, instead of a space.
    addTop(' ', p.end * 0.80f, scores);
    addTop('.', p.end * 0.08f, scores);
    addTop(',', p.end * 0.08f, scores);
    addTop('?', p.end * 0.04f, scores);
  } else {
    addTop(' ', 0.4f, scores);
    for (char c = '0'; number && c <= '9'; ++c) addTop(c, 0.05f, scores);
  }
  for (uint8_t i = 0; i < WordPredictor::kLetters; ++i) {
    addTop(static_cast<char>('a' + i), p.letters[i], scores);
  }
  // A word nobody predicted can still end here.
  if (!onTop(' ')) {
    if (topCount_ == kTop) --topCount_;
    top_[topCount_++] = ' ';
  }

  // Inside a word there is nothing to complete.
  if (length == 0) return;
  if (cursor_ < text_.size() && text_[cursor_] != ' ' && text_[cursor_] != '\n' && !isPunctuation(text_[cursor_])) {
    return;
  }
  const bool capital = startsUpper(typed, length);
  for (uint8_t i = 0; i < p.wordCount; ++i) {
    memcpy(words_[i], p.words[i], WordPredictor::kWordBytes);
    if (capital || caps_) capitalize(words_[i], caps_);
  }
  wordCount_ = p.wordCount;
}

uint8_t SmartEntry::ringSize() const {
  uint8_t fixed = 0;
  for (uint8_t i = 0; i < kFixedCount; ++i) fixed += onTop(kFixed[i]) ? 0 : 1;
  return topCount_ + fixed + wordCount_;
}

SmartEntry::Item SmartEntry::ringItem(uint8_t position) const {
  if (position < topCount_) return {false, kNoKey, top_[position]};
  position -= topCount_;
  for (uint8_t i = 0; i < kFixedCount; ++i) {
    if (onTop(kFixed[i])) continue;
    if (position-- == 0) return {false, i, kFixed[i]};
  }
  // The best word is the last of the ring: one turn to the left of the start.
  return {true, static_cast<uint8_t>(wordCount_ - 1 - position), '\0'};
}
