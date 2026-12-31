#include "voice/Codec.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace voice {
namespace {
constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int8_t base64Value(char c) {
  if (c >= 'A' && c <= 'Z') return static_cast<int8_t>(c - 'A');
  if (c >= 'a' && c <= 'z') return static_cast<int8_t>(c - 'a' + 26);
  if (c >= '0' && c <= '9') return static_cast<int8_t>(c - '0' + 52);
  if (c == '+' || c == '-') return 62;
  if (c == '/' || c == '_') return 63;
  return -1;
}

int8_t hexValue(char c) {
  if (c >= '0' && c <= '9') return static_cast<int8_t>(c - '0');
  if (c >= 'a' && c <= 'f') return static_cast<int8_t>(c - 'a' + 10);
  if (c >= 'A' && c <= 'F') return static_cast<int8_t>(c - 'A' + 10);
  return -1;
}
}  // namespace

void appendBase64(PString& out, const uint8_t* data, size_t length) {
  out.reserve(out.size() + (length + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 3 <= length; i += 3) {
    const uint32_t v = static_cast<uint32_t>(data[i]) << 16 | static_cast<uint32_t>(data[i + 1]) << 8 | data[i + 2];
    out += kAlphabet[v >> 18];
    out += kAlphabet[v >> 12 & 63];
    out += kAlphabet[v >> 6 & 63];
    out += kAlphabet[v & 63];
  }
  if (i < length) {
    const uint32_t v = static_cast<uint32_t>(data[i]) << 16 |
                       (i + 1 < length ? static_cast<uint32_t>(data[i + 1]) << 8 : 0);
    out += kAlphabet[v >> 18];
    out += kAlphabet[v >> 12 & 63];
    out += i + 1 < length ? kAlphabet[v >> 6 & 63] : '=';
    out += '=';
  }
}

void appendJson(PString& out, const char* text) {
  out += '"';
  for (; *text != '\0'; ++text) {
    const char c = *text;
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (c == '\n') {
      out += "\\n";
    } else if (static_cast<uint8_t>(c) < 0x20) {
      char code[8];
      snprintf(code, sizeof(code), "\\u%04x", static_cast<unsigned>(c));
      out += code;
    } else {
      out += c;
    }
  }
  out += '"';
}

size_t Base64Decoder::feed(const char* text, size_t length, uint8_t* out) {
  size_t used = 0;
  for (size_t i = 0; i < length; ++i) {
    if (text[i] == '=') {
      // "xx==" carries one byte and "xxx=" two.
      if (count_ == 2) out[used++] = static_cast<uint8_t>(bits_ >> 4);
      if (count_ == 3) {
        out[used++] = static_cast<uint8_t>(bits_ >> 10);
        out[used++] = static_cast<uint8_t>(bits_ >> 2);
      }
      reset();
      continue;
    }
    const int8_t v = base64Value(text[i]);
    if (v < 0) continue;
    bits_ = bits_ << 6 | static_cast<uint32_t>(v);
    if (++count_ == 4) {
      out[used++] = static_cast<uint8_t>(bits_ >> 16);
      out[used++] = static_cast<uint8_t>(bits_ >> 8);
      out[used++] = static_cast<uint8_t>(bits_);
      reset();
    }
  }
  return used;
}

// ---------------------------------------------------------------- JSON

void JsonStream::reset() {
  state_ = State::kStructure;
  path_[0] = '\0';
  depth_ = 0;
  overflow_ = 0;
  expectKey_ = false;
  backslash_ = false;
  hexLeft_ = 0;
  surrogate_ = 0;
  literalLength_ = 0;
  raw_ = nullptr;
  rawDepth_ = 0;
  rawString_ = rawEscape_ = false;
}

void JsonStream::feed(const char* text, size_t length) {
  size_t i = 0;
  while (i < length) {
    if (rawDepth_ > 0) {
      i += copyRaw(text + i, length - i);
    } else if (state_ == State::kKey || state_ == State::kString) {
      i += string(text + i, length - i);
    } else {
      structure(text[i++]);
    }
  }
}

// Copies an object up to its closing brace; returns how many bytes it took.
size_t JsonStream::copyRaw(const char* text, size_t length) {
  size_t n = 0;
  while (n < length && rawDepth_ > 0) {
    const char c = text[n++];
    if (rawEscape_) {
      rawEscape_ = false;
    } else if (rawString_) {
      if (c == '\\') rawEscape_ = true;
      if (c == '"') rawString_ = false;
    } else if (c == '"') {
      rawString_ = true;
    } else if (c == '{' || c == '[') {
      ++rawDepth_;
    } else if (c == '}' || c == ']') {
      --rawDepth_;
    }
  }
  const size_t room = raw_->size() < rawLimit_ ? rawLimit_ - raw_->size() : 0;
  raw_->append(text, n < room ? n : room);
  if (rawDepth_ == 0) raw_ = nullptr;
  return n;
}

void JsonStream::push(bool array) {
  if (depth_ >= kMaxDepth) {
    ++overflow_;
    return;
  }
  base_[depth_] = static_cast<uint16_t>(strlen(path_));
  array_[depth_] = array;
  ++depth_;
}

void JsonStream::pop() {
  if (overflow_ > 0) {
    --overflow_;
  } else if (depth_ > 0) {
    --depth_;
    path_[base_[depth_]] = '\0';
  }
  expectKey_ = false;
}

void JsonStream::structure(char c) {
  if (state_ == State::kLiteral) {
    const bool more = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == 'E';
    if (more) {
      if (literalLength_ < sizeof(literal_) - 1) literal_[literalLength_++] = c;
      return;
    }
    literal_[literalLength_] = '\0';
    state_ = State::kStructure;
    if (overflow_ == 0) handler_.onLiteral(path_, literal_);
  }
  if (depth_ == 0 && c != '{') return;  // between messages
  switch (c) {
    case '{':
      if (overflow_ == 0) handler_.onObject(path_);
      if (raw_ != nullptr) {
        raw_->assign("{");
        rawDepth_ = 1;
        return;
      }
      push(false);
      expectKey_ = true;
      return;
    case '[':
      push(true);
      expectKey_ = false;
      return;
    case '}':
    case ']':
      pop();
      return;
    case ',':
      if (overflow_ == 0 && depth_ > 0 && !array_[depth_ - 1]) {
        path_[base_[depth_ - 1]] = '\0';
        expectKey_ = true;
      }
      return;
    case '"':
      if (expectKey_ && overflow_ == 0) {
        state_ = State::kKey;
        const size_t used = strlen(path_);
        if (used > 0 && used < kMaxPath - 1) {
          path_[used] = '.';
          path_[used + 1] = '\0';
        }
      } else {
        state_ = State::kString;
      }
      return;
    case ':':
      expectKey_ = false;
      return;
    default:
      if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') {
        state_ = State::kLiteral;
        literal_[0] = c;
        literalLength_ = 1;
      }
      return;  // spaces
  }
}

// Consumes characters of a key or string value; returns how many.
size_t JsonStream::string(const char* text, size_t length) {
  if (hexLeft_ > 0) {
    const int8_t v = hexValue(text[0]);
    hex_ = static_cast<uint16_t>(hex_ << 4 | (v < 0 ? 0 : v));
    if (--hexLeft_ == 0) {
      if (hex_ >= 0xD800 && hex_ < 0xDC00) {
        surrogate_ = hex_;
      } else if (hex_ >= 0xDC00 && hex_ < 0xE000) {
        codepoint(surrogate_ == 0 ? 0xFFFD
                                  : 0x10000 + ((static_cast<uint32_t>(surrogate_) - 0xD800) << 10) + (hex_ - 0xDC00));
        surrogate_ = 0;
      } else {
        surrogate_ = 0;
        codepoint(hex_);
      }
    }
    return 1;
  }
  if (backslash_) {
    backslash_ = false;
    escaped(text[0]);
    return 1;
  }
  size_t run = 0;
  while (run < length && text[run] != '"' && text[run] != '\\') ++run;
  if (run > 0) {
    emit(text, run);
    return run;
  }
  if (text[0] == '\\') {
    backslash_ = true;
  } else {
    closeString();
  }
  return 1;
}

void JsonStream::escaped(char c) {
  switch (c) {
    case 'n': emit("\n", 1); return;
    case 'r': emit("\r", 1); return;
    case 't': emit("\t", 1); return;
    case 'b': emit("\b", 1); return;
    case 'f': emit("\f", 1); return;
    case 'u':
      hexLeft_ = 4;
      hex_ = 0;
      return;
    default: emit(&c, 1); return;
  }
}

void JsonStream::codepoint(uint32_t code) {
  char out[4];
  size_t n = 0;
  if (code < 0x80) {
    out[n++] = static_cast<char>(code);
  } else if (code < 0x800) {
    out[n++] = static_cast<char>(0xC0 | code >> 6);
    out[n++] = static_cast<char>(0x80 | (code & 63));
  } else if (code < 0x10000) {
    out[n++] = static_cast<char>(0xE0 | code >> 12);
    out[n++] = static_cast<char>(0x80 | (code >> 6 & 63));
    out[n++] = static_cast<char>(0x80 | (code & 63));
  } else {
    out[n++] = static_cast<char>(0xF0 | code >> 18);
    out[n++] = static_cast<char>(0x80 | (code >> 12 & 63));
    out[n++] = static_cast<char>(0x80 | (code >> 6 & 63));
    out[n++] = static_cast<char>(0x80 | (code & 63));
  }
  emit(out, n);
}

void JsonStream::emit(const char* text, size_t length) {
  if (overflow_ > 0) return;
  if (state_ == State::kString) {
    handler_.onString(path_, text, length, false);
    return;
  }
  const size_t used = strlen(path_);
  const size_t room = kMaxPath - 1 - used;
  if (length > room) length = room;
  memcpy(path_ + used, text, length);
  path_[used + length] = '\0';
}

void JsonStream::closeString() {
  const bool value = state_ == State::kString;
  state_ = State::kStructure;
  if (value && overflow_ == 0) handler_.onString(path_, "", 0, true);
}

// ----------------------------------------------------------- WebSocket

namespace ws {

size_t encode(uint8_t opcode, uint8_t* payload, size_t length, uint32_t mask, uint8_t* header) {
  size_t n = 0;
  header[n++] = static_cast<uint8_t>(0x80 | opcode);
  if (length < 126) {
    header[n++] = static_cast<uint8_t>(0x80 | length);
  } else if (length < 65536) {
    header[n++] = 0x80 | 126;
    header[n++] = static_cast<uint8_t>(length >> 8);
    header[n++] = static_cast<uint8_t>(length);
  } else {
    header[n++] = 0x80 | 127;
    for (int shift = 56; shift >= 0; shift -= 8) {
      header[n++] = static_cast<uint8_t>(static_cast<uint64_t>(length) >> shift);
    }
  }
  const uint8_t key[4] = {static_cast<uint8_t>(mask >> 24), static_cast<uint8_t>(mask >> 16),
                          static_cast<uint8_t>(mask >> 8), static_cast<uint8_t>(mask)};
  for (uint8_t i = 0; i < 4; ++i) header[n++] = key[i];
  for (size_t i = 0; i < length; ++i) payload[i] ^= key[i & 3];
  return n;
}

void Reader::reset() {
  headerLength_ = 0;
  inPayload_ = false;
  left_ = 0;
  controlLength_ = 0;
}

bool Reader::header() {
  final_ = (header_[0] & 0x80) != 0;
  opcode_ = header_[0] & 0x0F;
  const uint8_t size = header_[1] & 0x7F;
  if (size < 126) {
    left_ = size;
  } else {
    left_ = 0;
    const uint8_t bytes = size == 126 ? 2 : 8;
    for (uint8_t i = 0; i < bytes; ++i) left_ = left_ << 8 | header_[2 + i];
  }
  const bool control = (opcode_ & 0x8) != 0;
  // No extension was negotiated and server frames are never masked.
  return (header_[0] & 0x70) == 0 && (header_[1] & 0x80) == 0 && (!control || (final_ && left_ <= 125));
}

void Reader::finish() {
  inPayload_ = false;
  headerLength_ = 0;
  if ((opcode_ & 0x8) != 0) {
    handler_.onControl(opcode_, control_, controlLength_);
    controlLength_ = 0;
  } else if (final_) {
    handler_.onMessageEnd();
  }
}

bool Reader::feed(const uint8_t* data, size_t length) {
  size_t i = 0;
  while (i < length) {
    if (!inPayload_) {
      header_[headerLength_++] = data[i++];
      if (headerLength_ < 2) continue;
      const uint8_t size = header_[1] & 0x7F;
      const uint8_t need = size < 126 ? 2 : size == 126 ? 4 : 10;
      if (headerLength_ < need) continue;
      if (!header()) return false;
      inPayload_ = true;
      if (left_ == 0) finish();
      continue;
    }
    const size_t take = left_ < length - i ? static_cast<size_t>(left_) : length - i;
    if ((opcode_ & 0x8) != 0) {
      memcpy(control_ + controlLength_, data + i, take);
      controlLength_ = static_cast<uint8_t>(controlLength_ + take);
    } else {
      handler_.onData(reinterpret_cast<const char*>(data + i), take);
    }
    left_ -= take;
    i += take;
    if (left_ == 0) finish();
  }
  return true;
}

}  // namespace ws

// ---------------------------------------------------------------- gain

void StreamGain::process(int16_t* samples, size_t count) {
  if (count == 0) return;
  int32_t peak = 0;
  for (size_t i = 0; i < count; ++i) {
    const int32_t a = samples[i] < 0 ? -static_cast<int32_t>(samples[i]) : samples[i];
    if (a > peak) peak = a;
  }
  // The envelope falls to half in about 1.5 s at 16 kHz, so the pauses
  // between words keep the gain of the words.
  envelope_ -= static_cast<int32_t>(static_cast<int64_t>(envelope_) * static_cast<int64_t>(count) / 34000);
  if (peak > envelope_) envelope_ = peak;
  if (envelope_ < kFloor) envelope_ = kFloor;
  int32_t target = kTarget * 256 / envelope_;
  if (target < 256) target = 256;
  const int32_t from = gain_;
  for (size_t i = 0; i < count; ++i) {
    // Ramp over the block when rising, at once when it would clip.
    const int32_t gain = target < from ? target
                                       : from + static_cast<int32_t>(static_cast<int64_t>(target - from) *
                                                                     static_cast<int64_t>(i) / static_cast<int64_t>(count));
    int32_t s = samples[i] * gain / 256;
    if (s > 32767) s = 32767;
    if (s < -32768) s = -32768;
    samples[i] = static_cast<int16_t>(s);
  }
  gain_ = target;
}

// ----------------------------------------------------------- speakable

PString speakable(const char* text, size_t length, size_t maxBytes) {
  PString out;
  bool lineStart = true;
  size_t i = 0;
  while (i < length) {
    if (lineStart) {
      while (i < length && (text[i] == ' ' || text[i] == '\t')) ++i;
      if (i + 3 <= length && strncmp(text + i, "```", 3) == 0) {
        // The block goes up to the closing fence.
        size_t end = i + 3;
        while (end + 3 <= length && !(text[end - 1] == '\n' && strncmp(text + end, "```", 3) == 0)) ++end;
        i = end + 3 <= length ? end + 3 : length;
        while (i < length && text[i] != '\n') ++i;
        out += "O código está na tela.\n";
        if (i < length) ++i;
        continue;
      }
      while (i < length && (text[i] == '#' || text[i] == '>')) ++i;
      if (i + 1 < length && (text[i] == '-' || text[i] == '*' || text[i] == '+') && text[i + 1] == ' ') i += 2;
      while (i < length && text[i] == ' ') ++i;
      if (i >= length) break;
      lineStart = false;
    }
    const char c = text[i];
    if (c == '\n') {
      if (!out.empty() && out.back() != '\n') out += '\n';
      lineStart = true;
      ++i;
    } else if (c == '*' || c == '`' || c == '|' || c == '$' || (c == '_' && i + 1 < length && text[i + 1] == '_')) {
      i += c == '_' ? 2 : 1;
      if (c == '|') out += ' ';
    } else if (c == '[') {
      // [words](address) -> words; brackets alone stay.
      size_t close = i + 1;
      while (close < length && text[close] != ']' && text[close] != '\n') ++close;
      size_t end = close + 1;
      if (end < length && text[close] == ']' && text[end] == '(') {
        while (end < length && text[end] != ')' && text[end] != '\n') ++end;
        out.append(text + i + 1, close - i - 1);
        i = end < length ? end + 1 : length;
      } else {
        out += c;
        ++i;
      }
    } else if (length - i > 8 && (strncmp(text + i, "https://", 8) == 0 || strncmp(text + i, "http://", 7) == 0)) {
      out += "link";
      while (i < length && text[i] != ' ' && text[i] != '\n' && text[i] != ')') ++i;
    } else {
      out += c;
      ++i;
    }
  }
  while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
  if (out.size() > maxBytes) {
    size_t cut = maxBytes;
    while (cut > 0 && out[cut - 1] != '.' && out[cut - 1] != '!' && out[cut - 1] != '?' && out[cut - 1] != '\n') --cut;
    if (cut < maxBytes / 2) {
      cut = maxBytes;
      while (cut > 0 && (static_cast<uint8_t>(out[cut]) & 0xC0) == 0x80) --cut;
    }
    out.resize(cut);
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
  }
  return out;
}

}  // namespace voice
