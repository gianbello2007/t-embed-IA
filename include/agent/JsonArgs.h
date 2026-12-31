#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Psram.h"

// Arguments of a tool call: the JSON object a model wrote.  Strict on
// purpose: a call cut short or malformed must not run with half its
// arguments, so parse() fails unless the whole text is one valid object.
// Text, numbers and booleans of the object are kept; nested objects and
// arrays are checked and left out: only nested() tells that they came (the
// tool that has one sends the whole text to the computer).
namespace agent {

class JsonArgs {
 public:
  bool parse(const char* text, size_t length);
  bool parse(const PString& text) { return parse(text.data(), text.size()); }

  bool has(const char* key) const { return find(key) != nullptr; }
  bool nested(const char* key) const;  // an object or an array
  // The value as text ("" when missing); numbers and booleans as written.
  const char* text(const char* key) const;
  // A number, also when the model wrote it as text ("15").
  bool number(const char* key, double& out) const;
  long integer(const char* key, long fallback) const;
  bool boolean(const char* key, bool fallback) const;

 private:
  enum class Kind : uint8_t { kText, kNumber, kBoolean, kNull, kNested };
  struct Entry {
    PString key;
    PString value;
    Kind kind{Kind::kText};
  };
  static constexpr uint8_t kMaxDepth = 12;

  const Entry* find(const char* key) const;
  void space();
  bool literal(const char* word);
  bool string(PString* out);
  bool number(PString* out);
  bool skip(uint8_t depth);
  bool object();

  PVector<Entry> entries_;
  const char* at_{nullptr};
  const char* end_{nullptr};
};

}  // namespace agent
