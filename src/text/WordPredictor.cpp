#include "text/WordPredictor.h"

#include <math.h>
#include <string.h>

namespace {
constexpr size_t kHeader = 16;
constexpr size_t kModel = 27 * 27 * 27;
constexpr size_t kModelPadded = (kModel + 3) & ~static_cast<size_t>(3);
constexpr float kCentibelsPerCost = 3.0f;
// Words outside the list exist too (names): the letter model always has a say.
constexpr float kModelShare = 0.08f;

uint32_t readU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
         static_cast<uint32_t>(p[3]) << 24;
}

// Latin letters only take one or two bytes; anything else is not a letter.
uint32_t decode(const char* text, size_t length, size_t& index) {
  const uint8_t lead = static_cast<uint8_t>(text[index++]);
  if (lead < 0x80) return lead;
  if ((lead & 0xE0) == 0xC0 && index < length) {
    return static_cast<uint32_t>(lead & 0x1F) << 6 | (static_cast<uint8_t>(text[index++]) & 0x3F);
  }
  return 0xFFFD;
}

uint32_t lower(uint32_t c) {
  if (c >= 'A' && c <= 'Z') return c + 32;
  if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32;
  return c;
}
}  // namespace

char WordPredictor::fold(uint32_t codepoint) {
  const uint32_t c = lower(codepoint);
  if (c >= 'a' && c <= 'z') return static_cast<char>(c);
  if (c < 0xE0 || c > 0xFD) return 0;
  // à á â ã ä å æ ç è é ê ë ì í î ï ð ñ ò ó ô õ ö ÷ ø ù ú û ü ý
  static const char kBase[] = "aaaaaa\0ceeeeiiii\0nooooo\0\0uuuuy";
  return kBase[c - 0xE0];
}

size_t WordPredictor::wordLength(const char* text, size_t length) {
  size_t start = length;
  while (start > 0) {
    size_t at = start - 1;
    while (at > 0 && (static_cast<uint8_t>(text[at]) & 0xC0) == 0x80) --at;
    size_t index = at;
    if (fold(decode(text, length, index)) == 0) break;
    start = at;
  }
  return length - start;
}

uint8_t WordPredictor::foldWord(const char* text, size_t length, char* out) {
  uint8_t count = 0;
  for (size_t i = 0; i < length;) {
    const char c = fold(decode(text, length, i));
    if (c == 0 || count >= kMaxLetters) return 0xFF;
    out[count++] = c;
  }
  return count;
}

bool WordPredictor::begin(const uint8_t* data, size_t size) {
  words_ = nullptr;
  if (data == nullptr || size < kHeader + kModelPadded || memcmp(data, "TWP1", 4) != 0) return false;
  blocks_ = readU32(data + 8);
  const uint32_t bytes = readU32(data + 12);
  // Files embedded by the build may carry a trailing byte.
  if (blocks_ == 0 || blocks_ > 4096 || size - kHeader - kModelPadded < blocks_ * 4) return false;
  if (size - kHeader - kModelPadded - blocks_ * 4 < bytes) return false;
  next_ = data + kHeader;
  offsets_ = next_ + kModelPadded;
  words_ = offsets_ + blocks_ * 4;
  end_ = words_ + bytes;
  for (int i = 0; i < 256; ++i) weight_[i] = powf(10.0f, -kCentibelsPerCost * i / 100.0f);
  return true;
}

const uint8_t* WordPredictor::read(const uint8_t* at, Entry& out) const {
  if (at == nullptr || at + 2 > end_ || at + 2 + at[1] > end_) return nullptr;
  out.cost = at[0];
  out.length = at[1];
  out.text = reinterpret_cast<const char*>(at + 2);
  return at + 2 + at[1];
}

namespace {
int compare(const char* a, uint8_t aLength, const char* b, uint8_t bLength) {
  const int order = memcmp(a, b, aLength < bLength ? aLength : bLength);
  return order != 0 ? order : static_cast<int>(aLength) - bLength;
}
}  // namespace

const uint8_t* WordPredictor::find(const char* key, uint8_t length) const {
  Entry entry;
  char folded[kMaxLetters];
  // Last block that starts before the key; the key may begin inside it.
  uint32_t low = 0, high = blocks_;
  while (high - low > 1) {
    const uint32_t middle = (low + high) / 2;
    if (read(words_ + readU32(offsets_ + middle * 4), entry) == nullptr) return nullptr;
    const uint8_t count = foldWord(entry.text, entry.length, folded);
    if (compare(folded, count, key, length) < 0) {
      low = middle;
    } else {
      high = middle;
    }
  }
  const uint8_t* at = words_ + readU32(offsets_ + low * 4);
  while (true) {
    const uint8_t* after = read(at, entry);
    if (after == nullptr) return nullptr;
    const uint8_t count = foldWord(entry.text, entry.length, folded);
    if (compare(folded, count, key, length) >= 0) return at;
    at = after;
  }
}

namespace {
// The accents already typed must be the word's: "é" does not lead to "está".
bool agrees(const char* typed, size_t typedLength, const char* word, uint8_t wordLength) {
  size_t i = 0, k = 0;
  while (i < typedLength) {
    if (k >= wordLength) return false;
    const uint32_t a = lower(decode(typed, typedLength, i));
    const uint32_t b = decode(word, wordLength, k);
    if (a >= 0x80 && a != b) return false;
  }
  return true;
}

bool same(const char* typed, size_t typedLength, const char* word, uint8_t wordLength) {
  size_t i = 0, k = 0;
  while (i < typedLength && k < wordLength) {
    if (lower(decode(typed, typedLength, i)) != decode(word, wordLength, k)) return false;
  }
  return i == typedLength && k == wordLength;
}
}  // namespace

void WordPredictor::predict(const char* typed, size_t length, Prediction& out) const {
  memset(&out, 0, sizeof(out));
  char key[kMaxLetters];
  const uint8_t letters = foldWord(typed, length, key);
  if (!ready() || letters == 0xFF) return;

  float total = 0;
  if (letters > 0) {
    float best[kMaxWords] = {};
    Entry entry;
    char folded[kMaxLetters];
    const uint8_t* at = find(key, letters);
    while ((at = read(at, entry)) != nullptr) {
      const uint8_t count = foldWord(entry.text, entry.length, folded);
      if (count < letters || memcmp(folded, key, letters) != 0) break;
      if (!agrees(typed, length, entry.text, entry.length)) continue;
      const float weight = weight_[entry.cost];
      total += weight;
      if (count > letters) {
        out.letters[folded[letters] - 'a'] += weight;
      } else {
        out.end += weight;
        if (same(typed, length, entry.text, entry.length)) continue;  // already typed
      }
      // A long word saves more turns than a short one.
      const float value = weight * (count - letters + 1);
      uint8_t place = kMaxWords;
      while (place > 0 && value > best[place - 1]) --place;
      if (place == kMaxWords || entry.length >= kWordBytes) continue;
      for (uint8_t i = kMaxWords - 1; i > place; --i) {
        best[i] = best[i - 1];
        memcpy(out.words[i], out.words[i - 1], kWordBytes);
      }
      best[place] = value;
      memcpy(out.words[place], entry.text, entry.length);
      out.words[place][entry.length] = '\0';
      if (out.wordCount < kMaxWords) ++out.wordCount;
    }
  }

  // Mixed with the letter model, which also carries words not in the list.
  const float share = total > 0 ? kModelShare : 1.0f;
  const uint8_t a = letters >= 2 ? key[letters - 2] - 'a' + 1 : 0;
  const uint8_t b = letters >= 1 ? key[letters - 1] - 'a' + 1 : 0;
  const uint8_t* model = next_ + (a * 27 + b) * 27;
  const float scale = total > 0 ? (1.0f - share) / total : 0.0f;
  out.end = letters == 0 ? 0.0f : out.end * scale + share * model[0] / 255.0f;
  for (uint8_t i = 0; i < kLetters; ++i) {
    out.letters[i] = out.letters[i] * scale + share * model[i + 1] / 255.0f;
  }
}

bool WordPredictor::accented(const char* typed, size_t length, char* out, size_t outSize) const {
  char key[kMaxLetters];
  const uint8_t letters = foldWord(typed, length, key);
  if (!ready() || letters == 0 || letters == 0xFF) return false;
  // Words that differ only in the accents are neighbours, the most common first.
  Entry entry;
  Entry best = {nullptr, 0, 0};
  char folded[kMaxLetters];
  const uint8_t* at = find(key, letters);
  while ((at = read(at, entry)) != nullptr) {
    if (foldWord(entry.text, entry.length, folded) != letters || memcmp(folded, key, letters) != 0) break;
    if (same(typed, length, entry.text, entry.length)) return false;
    if (best.text == nullptr && agrees(typed, length, entry.text, entry.length)) best = entry;
  }
  if (best.text == nullptr || best.length >= outSize) return false;
  memcpy(out, best.text, best.length);
  out[best.length] = '\0';
  return true;
}
