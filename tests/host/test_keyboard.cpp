// Host tests: the smart keyboard (text/WordPredictor, text/SmartEntry) with
// the real word list, and how much turning a sentence takes compared with the
// 36-key keyboard of 1.1.0-rc.3.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "text/SmartEntry.h"
#include "text/WordPredictor.h"

static int failures = 0;
#define CHECK(cond)                                                           \
  do {                                                                        \
    if (!(cond)) {                                                            \
      std::fprintf(stderr, "%s:%d: falhou: %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                             \
    }                                                                         \
  } while (0)
#define CHECK_TEXT(entry, expected)                                                                      \
  do {                                                                                                   \
    if ((entry).text() != (expected)) {                                                                  \
      std::fprintf(stderr, "%s:%d: \"%s\" em vez de \"%s\"\n", __FILE__, __LINE__, (entry).text().c_str(), \
                   expected);                                                                            \
      ++failures;                                                                                        \
    }                                                                                                    \
  } while (0)

using Kind = SmartEntry::Kind;

static WordPredictor predictor;

static void type(SmartEntry& entry, const char* keys) {
  for (; *keys != '\0'; ++keys) CHECK(entry.typeKey(*keys));
}
static bool offers(const SmartEntry& entry, const char* word) {
  for (uint8_t i = 0; i < entry.wordCount(); ++i) {
    if (std::strcmp(entry.word(i), word) == 0) return true;
  }
  return false;
}

static void testData(const std::vector<uint8_t>& data) {
  WordPredictor other;
  CHECK(!other.begin(nullptr, 0));
  CHECK(!other.begin(data.data(), 100));
  CHECK(!other.begin(data.data(), data.size() - 10));  // cut short
  std::vector<uint8_t> wrong(data);
  wrong[0] = 'X';
  CHECK(!other.begin(wrong.data(), wrong.size()));
  // Without the list the keyboard still writes.
  SmartEntry entry;
  entry.begin(&other, Kind::kText, "", 100);
  type(entry, "oi ");
  CHECK_TEXT(entry, "Oi ");
}

static void testPrediction() {
  WordPredictor::Prediction p;
  predictor.predict("obrig", 5, p);
  CHECK(p.wordCount == 3);
  CHECK(std::strcmp(p.words[0], "obrigado") == 0 || std::strcmp(p.words[1], "obrigado") == 0);
  CHECK(p.letters[0] > 0.5f);  // a
  predictor.predict("voce", 4, p);
  CHECK(std::strcmp(p.words[0], "você") == 0);
  predictor.predict("VOC", 3, p);
  CHECK(std::strcmp(p.words[0], "você") == 0);
  // An accent already typed rules the others out.
  predictor.predict("é", 2, p);
  for (uint8_t i = 0; i < p.wordCount; ++i) CHECK(std::strncmp(p.words[i], "é", 2) == 0);
  // Not in the list: no words, but letters still come in a sensible order.
  predictor.predict("xqzk", 4, p);
  CHECK(p.wordCount == 0);
  predictor.predict("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 38, p);
  CHECK(p.wordCount == 0);
  // The first and the last word of the list, and past both ends.
  predictor.predict("a", 1, p);
  CHECK(p.wordCount == 3);
  predictor.predict("zz", 2, p);
  predictor.predict("zzzzzz", 6, p);
  CHECK(p.wordCount == 0);
}

static void testAccents() {
  char out[WordPredictor::kWordBytes];
  const char* const pairs[][2] = {{"nao", "não"}, {"voce", "você"}, {"tambem", "também"}, {"codigo", "código"},
                                  {"programacao", "programação"}, {"agua", "água"}, {"ja", "já"}, {"cabeca", "cabeça"}};
  for (const auto& pair : pairs) {
    const bool found = predictor.accented(pair[0], std::strlen(pair[0]), out, sizeof(out));
    CHECK(found);
    if (found) CHECK(std::strcmp(out, pair[1]) == 0);
  }
  // Right as they are, even with an accented sister.
  for (const char* word : {"esta", "e", "a", "pais", "casa", "não", "xyzw", "Como", "de"}) {
    CHECK(!predictor.accented(word, std::strlen(word), out, sizeof(out)));
  }
  CHECK(WordPredictor::wordLength("olá, você", std::strlen("olá, você")) == std::strlen("você"));
  CHECK(WordPredictor::wordLength("fim. ", 5) == 0);
  CHECK(WordPredictor::wordLength("", 0) == 0);
}

static void testWriting() {
  SmartEntry entry;
  entry.begin(&predictor, Kind::kText, "", 200);
  CHECK(entry.wordStart() && entry.topCount() == SmartEntry::kTopStart);
  type(entry, "voce");
  CHECK_TEXT(entry, "Voce");
  CHECK(offers(entry, "Você"));
  type(entry, " ");
  CHECK_TEXT(entry, "Você ");
  // Backspace undoes the accent, and it stays undone.
  entry.backspace();
  CHECK_TEXT(entry, "Voce");
  type(entry, " ");
  CHECK_TEXT(entry, "Voce ");
  type(entry, "nao.");
  CHECK_TEXT(entry, "Voce não. ");
  CHECK(entry.upper());
  type(entry, "ok");
  CHECK_TEXT(entry, "Voce não. Ok");
}

static void testWords() {
  SmartEntry entry;
  entry.begin(&predictor, Kind::kText, "", 200);
  type(entry, "obrig");
  uint8_t index = 0;
  while (index < entry.wordCount() && std::strcmp(entry.word(index), "Obrigado") != 0) ++index;
  CHECK(index < entry.wordCount());
  CHECK(entry.acceptWord(index));
  CHECK_TEXT(entry, "Obrigado ");
  CHECK(entry.finished() == "Obrigado");
  // Punctuation takes the place of the space put in.
  CHECK(entry.typeKey(','));
  CHECK_TEXT(entry, "Obrigado, ");
  entry.deleteWord();
  CHECK_TEXT(entry, "");
  type(entry, "obrig");
  CHECK(entry.acceptWord(0));
  entry.backspace();  // undoes the whole word
  CHECK_TEXT(entry, "Obrig");
  entry.backspace();
  CHECK_TEXT(entry, "Obri");
  // A space typed on purpose stays.
  entry.begin(&predictor, Kind::kText, "", 200);
  type(entry, "sim ");
  CHECK(entry.finished() == "Sim ");
  type(entry, "3.5 e 15:30");
  CHECK_TEXT(entry, "Sim 3.5 e 15:30");
}

static void testPlainAndCode() {
  SmartEntry entry;
  entry.begin(&predictor, Kind::kPlain, "", 60);
  type(entry, "nao.txt");
  CHECK_TEXT(entry, "nao.txt");
  entry.begin(&predictor, Kind::kPlain, "", 60);
  type(entry, "progra");
  CHECK(entry.acceptWord(0));
  CHECK(entry.text().find(' ') == std::string::npos);
  entry.begin(&predictor, Kind::kCode, "", 60);
  CHECK(entry.insert("ls -la"));
  CHECK_TEXT(entry, "ls -la");
  CHECK(entry.wordCount() == 0 && entry.topCount() == 0);
}

static void testShiftAndLimits() {
  SmartEntry entry;
  entry.begin(&predictor, Kind::kText, "Oi ", 6);
  entry.pressShift();
  CHECK(entry.upper());
  type(entry, "a");
  CHECK_TEXT(entry, "Oi A");
  CHECK(!entry.upper());
  entry.pressShift();
  entry.pressShift();
  CHECK(entry.locked());
  type(entry, "bc");
  CHECK_TEXT(entry, "Oi ABC");
  CHECK(!entry.typeKey('d'));  // full
  CHECK(!entry.typeKey('.'));
  CHECK_TEXT(entry, "Oi ABC");
  entry.pressShift();
  CHECK(!entry.upper());
  // Shift at the start of a sentence asks for a small letter.
  entry.begin(&predictor, Kind::kText, "", 50);
  entry.pressShift();
  type(entry, "e");
  CHECK_TEXT(entry, "e");
  // Accented capitals.
  entry.begin(&predictor, Kind::kText, "", 50);
  type(entry, "agua ");
  CHECK_TEXT(entry, "Água ");
  entry.wipe();
  CHECK(entry.text().empty());
}

static void testCursor() {
  SmartEntry entry;
  entry.begin(&predictor, Kind::kText, "não sei", 50);
  for (int i = 0; i < 4; ++i) CHECK(entry.moveCursor(-1));
  CHECK(entry.cursor() == 4);  // after "não"
  entry.backspace();
  CHECK_TEXT(entry, "nã sei");
  type(entry, "o");
  CHECK_TEXT(entry, "não sei");
  CHECK(entry.moveCursor(-1));
  CHECK(entry.wordCount() == 0);  // inside a word
  CHECK(entry.moveCursor(-1));
  CHECK(entry.moveCursor(-1));
  CHECK(!entry.moveCursor(-1));
  for (int i = 0; i < 7; ++i) CHECK(entry.moveCursor(1));
  CHECK(!entry.moveCursor(1));
}

// Every key and word is in the ring exactly once, whatever was typed.
static void testRing() {
  for (const char* text : {"", "a", "voc", "xqz", "Oi", "Oi ", "12", "fim.", "é"}) {
    SmartEntry entry;
    entry.begin(&predictor, Kind::kText, text, 100);
    const uint8_t size = entry.ringSize();
    int seen[256] = {}, words[3] = {};
    for (uint8_t i = 0; i < size; ++i) {
      const SmartEntry::Item item = entry.ringItem(i);
      if (item.word) {
        CHECK(item.index < entry.wordCount());
        ++words[item.index];
      } else {
        ++seen[static_cast<uint8_t>(item.key)];
      }
    }
    for (const char* key = SmartEntry::kFixed; *key != '\0'; ++key) CHECK(seen[static_cast<uint8_t>(*key)] == 1);
    for (uint8_t i = 0; i < entry.wordCount(); ++i) CHECK(words[i] == 1);
    if (entry.wordCount() > 0) CHECK(entry.ringItem(size - 1).word && entry.ringItem(size - 1).index == 0);
    const size_t length = std::strlen(text);
    CHECK(entry.ringStart() < size);
    if (WordPredictor::wordLength(text, length) > 0) CHECK(entry.onTop(' '));
  }
}

// ----------------------------------------------------------------- effort

struct Effort {
  int turns{0};
  int clicks{0};
};

static int distance(int from, int to, int size) {
  const int d = std::abs(from - to);
  return d < size - d ? d : size - d;
}

static std::string folded(const std::string& text) {
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    uint32_t c = static_cast<uint8_t>(text[i]);
    if (c >= 0xC0 && i + 1 < text.size()) c = (c & 0x1F) << 6 | (static_cast<uint8_t>(text[++i]) & 0x3F);
    const char letter = WordPredictor::fold(c);
    out += letter != 0 ? letter : static_cast<char>(c);
  }
  return out;
}

// The keyboard of 1.1.0-rc.3: 37 keys in one ring, accents on a second page
// (counted only as the letter, in its favour), no words.
static Effort oldKeyboard(const std::string& sentence) {
  static const char kKeys[] = "qwertyuiopasdfghjkl;zxcvbnm,.?^ ";
  Effort effort;
  int at = 0;
  for (char c : folded(sentence)) {
    const char* key = std::strchr(kKeys, c);
    if (key == nullptr) continue;
    const int to = static_cast<int>(key - kKeys);
    effort.turns += distance(at, to, 37);
    ++effort.clicks;
    at = to;
  }
  return effort;
}

// Someone who takes a word as soon as it shows up, and otherwise the letter.
static Effort smartKeyboard(const std::string& sentence, std::string& written) {
  SmartEntry entry;
  entry.begin(&predictor, Kind::kText, "", 500);
  Effort effort;
  const auto reach = [&](bool word, const char* text, char key) {
    const int size = entry.ringSize();
    for (int i = 0; i < size; ++i) {
      const SmartEntry::Item item = entry.ringItem(static_cast<uint8_t>(i));
      if (word ? item.word && std::strcmp(entry.word(item.index), text) == 0 : !item.word && item.key == key) {
        effort.turns += distance(entry.ringStart(), i, size);
        ++effort.clicks;
        if (word) entry.acceptWord(item.index); else entry.typeKey(item.key);
        return true;
      }
    }
    return false;
  };
  size_t i = 0;
  while (i < sentence.size()) {
    // The word that starts here.
    size_t end = i;
    while (end < sentence.size() && std::strchr(" .,?!:", sentence[end]) == nullptr) ++end;
    const std::string word = sentence.substr(i, end - i);
    const std::string letters = folded(word);
    bool taken = false;
    for (size_t k = 0; k < letters.size() && !taken; ++k) {
      if (letters.size() > 2) taken = reach(true, word.c_str(), 0);
      if (!taken) CHECK(reach(false, "", letters[k]));
    }
    // What comes after the word; a word taken already brought its space.
    i = end;
    if (i < sentence.size()) {
      const char sign = sentence[i++];
      if (sign != ' ') {
        CHECK(reach(false, "", sign));
        if (i < sentence.size()) ++i;  // its space came along
      } else if (!taken) {
        CHECK(reach(false, "", ' '));
      }
    }
  }
  written = entry.finished();
  return effort;
}

static void testEffort() {
  const char* const kSentences[] = {
      "Como funciona um foguete de água?",
      "Qual é a capital da Austrália?",
      "Me explica a diferença entre corrente e tensão.",
      "Escreva um resumo sobre a segunda guerra mundial.",
      "Hoje eu tenho prova de matemática, me ajuda a estudar?",
      "Quanto tempo demora para cozinhar um ovo?",
      "Traduza para o inglês: bom dia, tudo bem?",
      "Faça um programa em python que leia um sensor de temperatura.",
      "Quais são os melhores filmes de ficção científica?",
      "Não entendi, pode explicar de outro jeito?",
      "Me dá uma ideia de presente para minha mãe.",
      "Por que o céu fica vermelho no fim da tarde?",
  };
  Effort before, after;
  size_t characters = 0;
  for (const char* sentence : kSentences) {
    std::string written;
    const Effort a = oldKeyboard(sentence);
    const Effort b = smartKeyboard(sentence, written);
    if (written != sentence) std::printf("  escreveu: %s\n", written.c_str());
    before.turns += a.turns;
    before.clicks += a.clicks;
    after.turns += b.turns;
    after.clicks += b.clicks;
    characters += folded(sentence).size();
  }
  std::printf("  antes:  %.1f giros e %.2f cliques por letra\n  agora:  %.1f giros e %.2f cliques por letra\n",
              before.turns / double(characters), before.clicks / double(characters), after.turns / double(characters),
              after.clicks / double(characters));
  CHECK(after.turns * 5 < before.turns);
  CHECK(after.clicks < before.clicks);
}

int main() {
  std::ifstream file("data/words/pt.bin", std::ios::binary);
  const std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (!predictor.begin(data.data(), data.size())) {
    std::fprintf(stderr, "keyboard: data/words/pt.bin ausente ou malformado\n");
    return 1;
  }
  testData(data);
  testPrediction();
  testAccents();
  testWriting();
  testWords();
  testPlainAndCode();
  testShiftAndLimits();
  testCursor();
  testRing();
  testEffort();
  if (failures != 0) {
    std::fprintf(stderr, "keyboard: %d falha(s)\n", failures);
    return 1;
  }
  std::printf("keyboard: ok\n");
  return 0;
}
