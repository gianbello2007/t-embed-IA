#include "agent/JsonArgs.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace agent {
namespace {
int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void appendUtf8(PString& out, uint32_t code) {
  if (code < 0x80) {
    out += static_cast<char>(code);
  } else if (code < 0x800) {
    out += static_cast<char>(0xC0 | code >> 6);
    out += static_cast<char>(0x80 | (code & 63));
  } else if (code < 0x10000) {
    out += static_cast<char>(0xE0 | code >> 12);
    out += static_cast<char>(0x80 | (code >> 6 & 63));
    out += static_cast<char>(0x80 | (code & 63));
  } else {
    out += static_cast<char>(0xF0 | code >> 18);
    out += static_cast<char>(0x80 | (code >> 12 & 63));
    out += static_cast<char>(0x80 | (code >> 6 & 63));
    out += static_cast<char>(0x80 | (code & 63));
  }
}
}  // namespace

bool JsonArgs::parse(const char* text, size_t length) {
  entries_.clear();
  at_ = text;
  end_ = text + length;
  bool ok = object();
  if (ok) {
    space();
    ok = at_ == end_;
  }
  if (!ok) entries_.clear();
  at_ = end_ = nullptr;
  return ok;
}

const JsonArgs::Entry* JsonArgs::find(const char* key) const {
  for (const Entry& entry : entries_) {
    if (entry.kind != Kind::kNull && entry.kind != Kind::kNested && entry.key == key) return &entry;
  }
  return nullptr;
}

bool JsonArgs::nested(const char* key) const {
  for (const Entry& entry : entries_) {
    if (entry.kind == Kind::kNested && entry.key == key) return true;
  }
  return false;
}

const char* JsonArgs::text(const char* key) const {
  const Entry* entry = find(key);
  return entry != nullptr ? entry->value.c_str() : "";
}

bool JsonArgs::number(const char* key, double& out) const {
  const Entry* entry = find(key);
  if (entry == nullptr || entry->kind == Kind::kBoolean || entry->value.empty()) return false;
  char* rest = nullptr;
  const double value = strtod(entry->value.c_str(), &rest);
  if (rest == entry->value.c_str() || *rest != '\0' || !isfinite(value)) return false;
  out = value;
  return true;
}

long JsonArgs::integer(const char* key, long fallback) const {
  double value = 0;
  if (!number(key, value)) return fallback;
  if (value > 2000000000.0) return 2000000000L;
  if (value < -2000000000.0) return -2000000000L;
  return lround(value);
}

bool JsonArgs::boolean(const char* key, bool fallback) const {
  const Entry* entry = find(key);
  if (entry == nullptr) return fallback;
  if (entry->value == "true" || entry->value == "1") return true;
  if (entry->value == "false" || entry->value == "0") return false;
  return fallback;
}

void JsonArgs::space() {
  while (at_ < end_ && (*at_ == ' ' || *at_ == '\n' || *at_ == '\r' || *at_ == '\t')) ++at_;
}

bool JsonArgs::literal(const char* word) {
  const size_t length = strlen(word);
  if (static_cast<size_t>(end_ - at_) < length || memcmp(at_, word, length) != 0) return false;
  at_ += length;
  return true;
}

// At the opening quote.  `out` may be null (skipping).
bool JsonArgs::string(PString* out) {
  if (at_ >= end_ || *at_ != '"') return false;
  ++at_;
  uint32_t high = 0;  // first half of a surrogate pair
  while (at_ < end_) {
    const char c = *at_++;
    if (static_cast<uint8_t>(c) < 0x20) return false;
    uint32_t code = 0;
    if (c == '\\') {
      if (at_ >= end_) return false;
      const char e = *at_++;
      switch (e) {
        case '"':
        case '\\':
        case '/': code = static_cast<uint8_t>(e); break;
        case 'n': code = '\n'; break;
        case 'r': code = '\r'; break;
        case 't': code = '\t'; break;
        case 'b': code = '\b'; break;
        case 'f': code = '\f'; break;
        case 'u': {
          if (end_ - at_ < 4) return false;
          for (uint8_t i = 0; i < 4; ++i) {
            const int digit = hexDigit(*at_++);
            if (digit < 0) return false;
            code = code << 4 | static_cast<uint32_t>(digit);
          }
          if (code >= 0xD800 && code < 0xDC00) {
            if (high != 0 && out != nullptr) appendUtf8(*out, 0xFFFD);
            high = code;
            continue;
          }
          if (code >= 0xDC00 && code < 0xE000) {
            code = high != 0 ? 0x10000 + ((high - 0xD800) << 10) + (code - 0xDC00) : 0xFFFD;
            high = 0;
          }
          break;
        }
        default: return false;
      }
    }
    if (high != 0) {
      if (out != nullptr) appendUtf8(*out, 0xFFFD);
      high = 0;
    }
    if (c == '\\') {
      if (code == 0) code = 0xFFFD;  // no NUL inside C strings
      if (out != nullptr) appendUtf8(*out, code);
    } else if (c == '"') {
      return true;
    } else if (out != nullptr) {
      *out += c;
    }
  }
  return false;
}

bool JsonArgs::number(PString* out) {
  const char* from = at_;
  if (at_ < end_ && *at_ == '-') ++at_;
  const char* digits = at_;
  while (at_ < end_ && *at_ >= '0' && *at_ <= '9') ++at_;
  if (at_ == digits) return false;
  if (at_ < end_ && *at_ == '.') {
    digits = ++at_;
    while (at_ < end_ && *at_ >= '0' && *at_ <= '9') ++at_;
    if (at_ == digits) return false;
  }
  if (at_ < end_ && (*at_ == 'e' || *at_ == 'E')) {
    ++at_;
    if (at_ < end_ && (*at_ == '-' || *at_ == '+')) ++at_;
    digits = at_;
    while (at_ < end_ && *at_ >= '0' && *at_ <= '9') ++at_;
    if (at_ == digits) return false;
  }
  if (out != nullptr) out->assign(from, static_cast<size_t>(at_ - from));
  return true;
}

// Any value, checked and left out.
bool JsonArgs::skip(uint8_t depth) {
  space();
  if (at_ >= end_ || depth > kMaxDepth) return false;
  const char open = *at_;
  if (open == '"') return string(nullptr);
  if (open == 't') return literal("true");
  if (open == 'f') return literal("false");
  if (open == 'n') return literal("null");
  if (open != '{' && open != '[') return number(static_cast<PString*>(nullptr));
  const char close = open == '{' ? '}' : ']';
  ++at_;
  space();
  if (at_ < end_ && *at_ == close) {
    ++at_;
    return true;
  }
  while (true) {
    if (open == '{') {
      space();
      if (!string(nullptr)) return false;
      space();
      if (at_ >= end_ || *at_++ != ':') return false;
    }
    if (!skip(static_cast<uint8_t>(depth + 1))) return false;
    space();
    if (at_ >= end_) return false;
    const char c = *at_++;
    if (c == close) return true;
    if (c != ',') return false;
  }
}

bool JsonArgs::object() {
  space();
  if (at_ >= end_ || *at_++ != '{') return false;
  space();
  if (at_ < end_ && *at_ == '}') {
    ++at_;
    return true;
  }
  while (true) {
    space();
    Entry entry;
    if (!string(&entry.key)) return false;
    space();
    if (at_ >= end_ || *at_++ != ':') return false;
    space();
    if (at_ >= end_) return false;
    if (*at_ == '"') {
      if (!string(&entry.value)) return false;
    } else if (*at_ == '{' || *at_ == '[') {
      if (!skip(1)) return false;
      entry.kind = Kind::kNested;
    } else if (literal("true")) {
      entry.kind = Kind::kBoolean;
      entry.value = "true";
    } else if (literal("false")) {
      entry.kind = Kind::kBoolean;
      entry.value = "false";
    } else if (literal("null")) {
      entry.kind = Kind::kNull;
    } else {
      entry.kind = Kind::kNumber;
      if (!number(&entry.value)) return false;
    }
    entries_.push_back(std::move(entry));
    space();
    if (at_ >= end_) return false;
    const char c = *at_++;
    if (c == '}') return true;
    if (c != ',') return false;
  }
}

}  // namespace agent
