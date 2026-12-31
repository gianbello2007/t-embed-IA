// The AI agent's logic: tool arguments, declarations, melodies, lights and
// reminders.  With an argument, prints the declarations for test_agent.py.
#include <cstdlib>
#include <string>

#include "agent/JsonArgs.h"
#include "agent/LedShow.h"
#include "agent/Melody.h"
#include "agent/Notebook.h"
#include "agent/ReminderBook.h"
#include "agent/ToolSpecs.h"

using namespace agent;

#define CHECK(condition)                                         \
  do {                                                           \
    if (!(condition)) {                                          \
      printf("FALHA %s:%d: %s\n", __FILE__, __LINE__, #condition); \
      exit(1);                                                   \
    }                                                            \
  } while (0)

static void testArgs() {
  JsonArgs a;
  CHECK(a.parse(R"( {"texto":"ol\u00e1 \ud83d\ude00\n\"x\"","n":12.5,"s":"15","ok":true,"nada":null,"lista":[1,{"a":[]}],"o":{"b":"c"}} )"));
  CHECK(std::string(a.text("texto")) == "olá 😀\n\"x\"");
  double n = 0;
  CHECK(a.number("n", n) && n == 12.5);
  CHECK(a.integer("s", 0) == 15);
  CHECK(a.integer("falta", 7) == 7);
  CHECK(a.boolean("ok", false));
  CHECK(!a.has("nada") && !a.has("lista") && !a.has("o"));
  CHECK(a.nested("lista") && a.nested("o") && !a.nested("texto") && !a.nested("nada"));
  CHECK(!a.number("ok", n));
  CHECK(a.parse("{}") && !a.has("texto"));
  // Anything that is not one whole object is refused, at every cut.
  const std::string whole = R"({"a":"b\u00e9","c":[1,2,{"d":-1.5e3}],"e":false})";
  CHECK(a.parse(whole.data(), whole.size()));
  for (size_t cut = 0; cut < whole.size(); ++cut) {
    const std::string part = whole.substr(0, cut);
    CHECK(!a.parse(part.data(), part.size()));
    CHECK(!a.has("a"));
  }
  for (const char* bad : {"", "[]", "\"x\"", "{\"a\":1,}", "{\"a\" 1}", "{a:1}", "{\"a\":01x}", "{\"a\":tru}", "{}{}",
                          "{\"a\":\"\x01\"}", "{\"a\":\"\\q\"}", "{\"a\":1.}", "{\"a\":[1,]}", "{\"a\":[1}"}) {
    CHECK(!a.parse(bad, strlen(bad)));
  }
  std::string deep = "{\"a\":";
  deep += std::string(5000, '[') + std::string(5000, ']') + "}";
  CHECK(!a.parse(deep.data(), deep.size()));
  CHECK(a.parse(R"({"n":1e300})") && a.integer("n", 0) == 2000000000L);
}

static void testMelody() {
  PVector<Note> notes;
  PString bad;
  CHECK(parseMelody("A4:100 -:50, do5 F#3:200 Bb4", notes, bad));
  CHECK(notes.size() == 5);
  CHECK(notes[0].hz == 440 && notes[0].ms == 100);
  CHECK(notes[1].hz == 0 && notes[1].ms == 50);
  CHECK(notes[2].hz == 523 && notes[2].ms == 250);
  CHECK(notes[3].hz == 185);
  CHECK(notes[4].hz == 466);
  CHECK(parseMelody("sol4:100", notes, bad) && notes[0].hz == 392);
  for (const char* text : {"H4:100", "C9:100", "C4:", "C4:9", "C4:100x", "C4:99999", "4", ""}) {
    CHECK(!parseMelody(text, notes, bad));
  }
  std::string many;
  for (int i = 0; i < 200; ++i) many += "C4:10 ";
  CHECK(!parseMelody(many.c_str(), notes, bad));
  for (const char* name : {"aviso", "sucesso", "erro", "alarme"}) {
    CHECK(melodyFor(name) != nullptr && parseMelody(melodyFor(name), notes, bad));
    PVector<int16_t> pcm;
    renderMelody(notes, 16000, pcm);
    CHECK(pcm.size() == 16u * melodyMs(notes));
    int peak = 0;
    for (int16_t s : pcm) peak = std::max(peak, abs(s));
    CHECK(peak > 8000);
  }
  CHECK(melodyFor("x") == nullptr);
}

static void testLeds() {
  uint32_t color = 0;
  CHECK(LedShow::parseColor("#0a141E", color) && color == 0x0A141E);
  CHECK(LedShow::parseColor("azul", color) && color == 0x0000FF);
  CHECK(!LedShow::parseColor("#12345", color) && !LedShow::parseColor("#12345G", color) && !LedShow::parseColor("", color));
  LedShow show;
  show.color = 0xFF8000;
  uint8_t out[LedShow::kCount][3];
  for (const char* name : {"fixo", "piscar", "respirar", "girar", "arco-iris"}) {
    CHECK(LedShow::parseEffect(name, show.effect));
    int lit = 0;
    for (uint32_t ms = 0; ms < 5000; ms += 33) {
      show.frame(ms, out);
      for (auto& led : out) lit += led[0] + led[1] + led[2] > 0;
    }
    CHECK(lit > 0);
  }
  show.effect = LedShow::Effect::kSolid;
  show.frame(0, out);
  CHECK(out[7][0] == 255 && out[7][1] == 128 && out[7][2] == 0);
  CHECK(!LedShow::parseEffect("normal", show.effect));
}

static uint32_t at(int year, int month, int day, int hour, int minute) {
  struct tm t = {};
  t.tm_year = year - 1900;
  t.tm_mon = month - 1;
  t.tm_mday = day;
  t.tm_hour = hour;
  t.tm_min = minute;
  t.tm_isdst = -1;
  return static_cast<uint32_t>(mktime(&t));
}

static void testReminders() {
  setenv("TZ", "BRT3", 1);
  tzset();
  const uint32_t now = at(2026, 12, 31, 14, 30);  // a Thursday
  CHECK(ReminderBook::parseWhen("18:30", now) == at(2026, 12, 31, 18, 30));
  CHECK(ReminderBook::parseWhen("07:00", now) == at(2027, 1, 1, 7, 0));
  CHECK(ReminderBook::parseWhen("2027-01-03 09:15", now) == at(2027, 1, 3, 9, 15));
  CHECK(ReminderBook::parseWhen("2027-01-03T09:15:00", now) == at(2027, 1, 3, 9, 15));
  for (const char* bad : {"", "amanhã", "25:00", "12:60", "2026-12-30 10:00", "2027-02-30 10:00", "2027-13-01 10:00",
                          "18:30h", "2027-01-03 09:15x"}) {
    CHECK(ReminderBook::parseWhen(bad, now) == 0);
  }
  CHECK(ReminderBook::parseWhen("18:30", 0) == 0);

  ReminderBook book;
  const uint16_t cake = book.addIn(600, " tirar\n o  bolo ", now, 100);
  const uint16_t gym = book.addAt(at(2027, 1, 1, 7, 0), Repeat::kWeekdays, "academia");
  const uint16_t soon = book.addIn(60, "chá", now, 100);
  CHECK(cake != 0 && gym != 0 && soon != 0 && cake != gym);
  CHECK(book.all()[0].id == soon && book.all()[1].text == "tirar o bolo" && book.all()[2].id == gym);
  char label[40];
  ReminderBook::whenLabel(book.all()[1], now, 100, label, sizeof(label));
  CHECK(std::string(label) == "em 10 min");
  ReminderBook::whenLabel(book.all()[2], now, 100, label, sizeof(label));
  CHECK(std::string(label) == "amanhã 07:00");

  PString saved;
  book.save(saved);
  ReminderBook again;
  again.load(saved.c_str());
  PString twice;
  again.save(twice);
  CHECK(saved == twice && again.all().size() == 3);
  again.load("lixo\n0 5 0 x\n3 99 9 y\n4 1800000000 0 ok\n");
  CHECK(again.all().size() == 1 && again.all()[0].text == "ok");

  Reminder fired;
  CHECK(!book.takeDue(now, 100, fired));
  CHECK(!book.takeDue(0, 100000, fired));  // clock unknown: nothing on the calendar rings
  CHECK(book.takeDue(now + 60, 160, fired) && fired.id == soon);
  CHECK(book.takeDue(now + 5000, 0, fired) && fired.id == cake);
  // Friday 07:00 repeats on Monday, with a new number and still one entry.
  CHECK(book.takeDue(at(2027, 1, 1, 7, 0), 0, fired) && fired.id == gym);
  CHECK(book.all().size() == 1 && book.all()[0].due == at(2027, 1, 4, 7, 0));
  // Months with the board off: rings once and goes on from now.
  const uint32_t later = at(2027, 6, 15, 12, 0);
  CHECK(book.takeDue(later, 0, fired) && !book.takeDue(later, 0, fired));
  CHECK(book.all()[0].due == at(2027, 6, 16, 7, 0));
  CHECK(book.remove(book.all()[0].id) && book.all().empty() && !book.remove(1));

  // Before the clock is known a timer counts from the uptime.
  const uint16_t early = book.addIn(300, "ovo", 0, 50);
  book.save(saved);
  CHECK(early != 0 && saved.empty());
  CHECK(!book.takeDue(0, 349, fired));
  CHECK(book.synced(now, 100) && book.all()[0].due == now + 250 && !book.synced(now, 101));
  CHECK(book.takeDue(now + 250, 0, fired) && fired.text == "ovo");
  for (size_t i = 0; i < ReminderBook::kMax; ++i) CHECK(book.addIn(60, "x", now, 0) != 0);
  CHECK(book.addIn(60, "x", now, 0) == 0);
  std::string longText;
  for (int i = 0; i < 60; ++i) longText += "é";
  book.remove(book.all()[0].id);
  CHECK(book.addIn(1, longText.c_str(), now, 0) != 0 && book.all()[0].text.size() == 80);
}

static void testSpecs() {
  for (uint8_t i = 0; i < kToolCount; ++i) {
    const ToolSpec& spec = toolSpec(static_cast<ToolId>(i));
    CHECK(static_cast<uint8_t>(spec.id) == i);
    ToolId found;
    CHECK(findTool(spec.name, found) && found == spec.id);
    char small[24];
    JsonArgs none;
    describeCall(spec.id, none, small, sizeof(small));
    CHECK(strlen(small) > 0 && strlen(small) < sizeof(small));
  }
  ToolId id;
  CHECK(!findTool("rm", id) && !findTool("", id));
  JsonArgs a;
  char text[40];
  CHECK(a.parse(R"({"caminho":"/T-EMBED-AI/DOCUMENTS/lista.txt"})"));
  describeCall(ToolId::kWriteFile, a, text, sizeof(text));
  CHECK(std::string(text) == "Gravar lista.txt");
  CHECK(a.parse(R"({"texto":"ééééééééééééééééééééééééééééééé"})"));
  describeCall(ToolId::kAddReminder, a, text, sizeof(text));
  CHECK(strlen(text) < sizeof(text) && std::string(text).find("…") != std::string::npos);
  CHECK(a.parse(R"({"brilho":40,"volume":70})"));
  describeCall(ToolId::kAdjust, a, text, sizeof(text));
  CHECK(std::string(text) == "Ajustar: brilho em 40%, volume em 70%");
}

static void testNotebook() {
  PString notes;
  CHECK(addNote(notes, "  Prefere\n respostas   curtas ") == NoteResult::kAdded);
  CHECK(notes == "Prefere respostas curtas\n");
  CHECK(addNote(notes, "prefere respostas curtas") == NoteResult::kKnown);
  CHECK(addNote(notes, " \n ") == NoteResult::kEmpty);
  CHECK(addNote(notes, "Estuda de noite") == NoteResult::kAdded);
  CHECK(forgetNotes(notes, "NOITE") == 1 && notes == "Prefere respostas curtas\n");
  CHECK(forgetNotes(notes, "gato") == 0 && forgetNotes(notes, "") == 0);
  CHECK(forgetNotes(notes, "*") == 1 && notes.empty());
  int count = 0;
  while (true) {
    std::string fact = std::to_string(count) + std::string(200, 'x') + "é";
    if (addNote(notes, fact.c_str()) != NoteResult::kAdded) break;
    ++count;
  }
  CHECK(count > 15 && notes.size() <= kMaxNotesBytes);
  PString one;
  CHECK(addNote(one, (std::string(299, 'x') + "éé").c_str()) == NoteResult::kAdded && one.size() == 300);

  for (const char* path : {"/T-EMBED-AI/CONFIG", "/t-embed-ai/config/ai.json", "/T-EMBED-AI/CHATS/a.jsonl",
                           "/T-EMBED-AI/TEMP/x", "/T-EMBE~1/CONFIG/a", "/T-EMBED-AI./CONFIG/a", "/T-EMBED-AI/CONFIG /a",
                           "/T-EMBED-AI/CONFIG.", "notas.txt", "", "/a\\b"}) {
    CHECK(pathAccess(path) == PathAccess::kDenied);
  }
  CHECK(pathAccess("/T-EMBED-AI/LOGS/system.log") == PathAccess::kReadOnly);
  for (const char* path : {"/", "/notas.txt", "/T-EMBED-AI", "/T-EMBED-AI/DOCUMENTS/lista.txt", "/T-EMBED-AI/CONFIGS/a"}) {
    CHECK(pathAccess(path) == PathAccess::kOpen);
  }
  CHECK(looksLikeText("olá\n", 5) && !looksLikeText("\x89PNG\0", 5) && looksLikeText("", 0));
  CHECK(wholeText("aé", 3) == 3 && wholeText("aé", 2) == 1 && wholeText("abc", 2) == 2 && wholeText("€", 2) == 0);
}

int main(int argc, char** argv) {
  if (argc > 1) {
    PString out;
    const std::string which = argv[1];
    if (which == "claude") claudeTools(out, true);
    if (which == "claude-sem-busca") claudeTools(out, false);
    if (which == "gemini") geminiTools(out, true);
    if (which == "voz") liveTools(out, true);
    if (which == "voz-sem-busca") liveTools(out, false);
    if (which == "gemini-sem-busca") geminiTools(out, false);
    printf("%s\n", out.c_str());
    return 0;
  }
  testArgs();
  testMelody();
  testLeds();
  testReminders();
  testSpecs();
  testNotebook();
  printf("agent tests OK\n");
  return 0;
}
