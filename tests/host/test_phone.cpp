// The board's side of the phone app (src/phone): screen compression and a
// session over a fake connection, with a folder in the place of the MicroSD.
#include <SD.h>
#include <sys/stat.h>

#include <random>
#include <set>

#include "hardware/SpiBus.h"
#include "hardware/Storage.h"
#include "phone/ScreenCodec.h"
#include "phone/Session.h"
#include "usb/TransferProtocol.h"

SerialStub Serial;
SdStub SD;
namespace {
uint32_t clockMs = 1000;
int locks = 0;
int checks = 0;
}  // namespace
uint32_t millis() { return clockMs; }
uint32_t micros() { return clockMs * 1000; }
bool SpiBus::lock(TickType_t) {
  if (locks++ != 0) abort();  // it is not recursive on the board
  return true;
}
void SpiBus::unlock() { --locks; }
bool Storage::isMounted() const { return true; }
bool Storage::isSystemPath(const char* path) {
  return strcmp(path, "/") == 0 || strcmp(path, "/T-EMBED-AI") == 0 || strcmp(path, "/T-EMBED-AI/TEMP") == 0;
}

using namespace phone;

#define CHECK(condition)                                               \
  do {                                                                 \
    ++checks;                                                          \
    if (!(condition)) {                                                \
      printf("FALHA %s:%d: %s\n", __FILE__, __LINE__, #condition);     \
      exit(1);                                                         \
    }                                                                  \
  } while (0)

namespace {

struct Message {
  Type type;
  uint8_t id;
  std::string body;
  Reader reader() const { return Reader(reinterpret_cast<const uint8_t*>(body.data()), body.size()); }
};

struct FakePipe : Pipe {
  std::string incoming, outgoing;
  bool up{true};
  size_t step{4096};  // how much each read delivers
  bool open() const override { return up; }
  size_t read(uint8_t* out, size_t size) override {
    const size_t n = min(min(size, step), incoming.size());
    memcpy(out, incoming.data(), n);
    incoming.erase(0, n);
    return n;
  }
  bool write(const uint8_t* data, size_t size) override {
    if (up) outgoing.append(reinterpret_cast<const char*>(data), size);
    return up;
  }
  void close() override { up = false; }
  size_t chunk() const override { return 982; }
  uint32_t window() const override { return 16384; }

  void say(Type type, uint8_t id, const std::string& body = "") {
    incoming += static_cast<char>(type);
    incoming += static_cast<char>(id);
    incoming += static_cast<char>(body.size() & 0xFF);
    incoming += static_cast<char>(body.size() >> 8);
    incoming += body;
  }
  std::vector<Message> heard() {
    std::vector<Message> all;
    while (outgoing.size() >= kHeader) {
      const size_t n = static_cast<uint8_t>(outgoing[2]) | static_cast<uint8_t>(outgoing[3]) << 8;
      CHECK(outgoing.size() >= kHeader + n);
      all.push_back({static_cast<Type>(outgoing[0]), static_cast<uint8_t>(outgoing[1]), outgoing.substr(kHeader, n)});
      outgoing.erase(0, kHeader + n);
    }
    CHECK(outgoing.empty());
    return all;
  }
};

struct FakeBoard : Board {
  std::string name, typed, editing;
  std::vector<InputEventType> presses;
  bool keyboard{false}, done{false}, watching{false}, ready{false};
  std::vector<uint16_t> screen = std::vector<uint16_t>(320 * 170);
  int changes{0};
  void greeted(const char* n) override { name = n; }
  void status(Status& out) override {
    out = Status();
    out.battery = 76;
    strcpy(out.screen, "Início");
  }
  void press(InputEventType type) override { presses.push_back(type); }
  bool type(const char* text, size_t length, bool d) override {
    if (!keyboard) return false;
    typed.append(text, length);
    done = d;
    return true;
  }
  void setClock(uint32_t) override {}
  bool offerWifi(WifiOffer&, const char*& why) override {
    why = "sem Wi-Fi";
    return false;
  }
  bool watch(bool on) override {
    CHECK(watching != on);  // balanced
    watching = on;
    ready = on;
    return true;
  }
  const uint16_t* takeFrame() override { return ready ? screen.data() : nullptr; }
  void frameDone() override { ready = false; }
  const char* inUse(const char* path) override { return editing == path ? "aberto" : nullptr; }
  void filesChanged() override { ++changes; }
  void moving(const char*, bool, uint32_t, uint32_t) override {}
};

std::string le32(uint32_t v) {
  std::string s;
  for (int i = 0; i < 4; ++i) s += static_cast<char>(v >> (8 * i));
  return s;
}
std::string str16(const std::string& s) { return std::string{static_cast<char>(s.size()), static_cast<char>(s.size() >> 8)} + s; }
uint32_t crcOf(const std::string& s) { return xfer::crc32(reinterpret_cast<const uint8_t*>(s.data()), s.size()); }

std::string cardText(const char* path) {
  FILE* file = fopen(SD.host(path).c_str(), "rb");
  if (file == nullptr) return "<não existe>";
  std::string s;
  for (int c; (c = fgetc(file)) != EOF;) s += static_cast<char>(c);
  fclose(file);
  return s;
}
void putOnCard(const char* path, const std::string& text) {
  FILE* file = fopen(SD.host(path).c_str(), "wb");
  fwrite(text.data(), 1, text.size(), file);
  fclose(file);
}
std::string noise(size_t size, unsigned seed) {
  std::mt19937 random(seed);
  std::string s(size, 0);
  for (char& c : s) c = static_cast<char>(random());
  return s;
}

struct Rig {
  Storage storage;
  SpiBus bus;
  FileOps files;
  FakeBoard board;
  Upload upload;
  FakePipe pipe;
  std::unique_ptr<Session> session;
  Rig() { files.begin(storage, bus); }
  ~Rig() {
    session.reset();
    dropUpload(upload, files);
  }
  void connect(bool greet = true) {
    session.reset();
    pipe = FakePipe();
    session.reset(new Session(pipe, board, files, upload));
    CHECK(session->begin());
    if (!greet) return;
    pipe.say(Type::kHello, 1, std::string("\x01\x05", 2) + "Pixel");
    run();
    const auto m = pipe.heard();
    CHECK(m.size() == 2 && m[0].type == Type::kInfo && m[0].id == 1 && m[1].type == Type::kStatusIs);
  }
  void run() {
    for (int i = 0; i < 100000 && session->work(); ++i) {
    }
  }
  std::vector<Message> ask(Type type, uint8_t id, const std::string& body) {
    pipe.say(type, id, body);
    run();
    return pipe.heard();
  }
  void expect(Type type, const std::string& body, Type answer, int code = -1) {
    const auto m = ask(type, 9, body);
    CHECK(m.size() == 1 && m[0].id == 9);
    if (m[0].type != answer) printf("resposta %02x: %s\n", static_cast<int>(m[0].type), m[0].body.c_str());
    CHECK(m[0].type == answer);
    if (code >= 0) CHECK(static_cast<uint8_t>(m[0].body[0]) == code);
  }
};

void testCodec() {
  std::mt19937 random(7);
  std::vector<uint16_t> before(320 * 170), now, screen;
  std::vector<uint8_t> coded(screencodec::bound(320 * 170));
  screen = before;
  for (int round = 0; round < 60; ++round) {
    now = before;
    // Rectangles, text-like noise, and now and then a photo.
    for (int r = random() % 6; r > 0; --r) {
      const int x = random() % 320, y = random() % 170, w = random() % (321 - x), h = random() % (171 - y);
      const uint16_t color = static_cast<uint16_t>(random());
      const int kind = random() % 3;
      for (int j = y; j < y + h; ++j) {
        for (int i = x; i < x + w; ++i) now[j * 320 + i] = kind == 0 ? color : kind == 1 ? static_cast<uint16_t>(color + random() % 9) : static_cast<uint16_t>(random());
      }
    }
    const bool key = round % 10 == 0;
    const size_t n = screencodec::encode(key ? nullptr : before.data(), now.data(), 320, 170, coded.data());
    CHECK(n <= coded.size());
    if (key) std::fill(screen.begin(), screen.end(), 0);
    CHECK(screencodec::decode(coded.data(), n, screen.data(), 320, 170));
    CHECK(screen == now);
    before = now;
  }
  CHECK(screencodec::encode(before.data(), before.data(), 320, 170, coded.data()) == 0);
  // Damaged data never writes outside the screen (AddressSanitizer watches).
  for (int round = 0; round < 3000; ++round) {
    const size_t n = random() % 400;
    std::vector<uint8_t> junk(n);
    for (uint8_t& b : junk) b = static_cast<uint8_t>(random());
    screencodec::decode(junk.data(), n, screen.data(), 320, 170);
  }
}

void testBasics() {
  Rig rig;
  // Before the greeting nothing is answered.
  rig.connect(false);
  CHECK(rig.ask(Type::kList, 2, "/").empty());
  CHECK(rig.ask(Type::kInput, 0, std::string("\x02\x01", 2)).empty() && rig.board.presses.empty());
  rig.connect();
  CHECK(rig.board.name == "Pixel");

  // Frames cut anywhere.
  rig.pipe.step = 1;
  const auto pong = rig.ask(Type::kPing, 7, "abc");
  CHECK(pong.size() == 1 && pong[0].type == Type::kPong && pong[0].body == "abc" && pong[0].id == 7);
  rig.pipe.step = 4096;

  rig.ask(Type::kInput, 0, std::string("\x00\x03", 2));
  rig.ask(Type::kInput, 0, std::string("\x05\x01", 2));
  rig.ask(Type::kInput, 0, std::string("\x06\x01", 2));  // no such event
  CHECK(rig.board.presses.size() == 4 && rig.board.presses[3] == InputEventType::kBackLongPress);

  rig.expect(Type::kText, std::string("\0oi", 3), Type::kError, static_cast<int>(Error::kNoKeyboard));
  rig.board.keyboard = true;
  rig.expect(Type::kText, std::string("\x01", 1) + "olá", Type::kOk);
  CHECK(rig.board.typed == "olá" && rig.board.done);
  rig.expect(Type::kWifi, "", Type::kError, static_cast<int>(Error::kNoWifi));
  rig.expect(static_cast<Type>(0x70), "x", Type::kError, static_cast<int>(Error::kBadRequest));

  // A length no frame can have ends the connection.
  rig.pipe.incoming = std::string("\x02\x01\xFF\xFF", 4);
  rig.run();
  CHECK(!rig.session->alive());
}

void testFiles() {
  Rig rig;
  rig.connect();
  putOnCard("/notas.txt", "oi");
  ::mkdir(SD.host("/Fotos").c_str(), 0755);
  const auto entries = rig.ask(Type::kList, 3, "/");
  CHECK(entries.size() == 1 && entries[0].type == Type::kEntries);
  Reader r = entries[0].reader();
  std::set<std::string> names;
  CHECK(r.u8() == 1);
  while (r.left() > 0) {
    char name[256];
    const uint8_t folder = r.u8();
    const uint32_t size = r.u32();
    r.u32();
    CHECK(r.text(r.u8(), name, sizeof(name)));
    names.insert(name);
    if (strcmp(name, "notas.txt") == 0) CHECK(folder == 0 && size == 2);
    if (strcmp(name, "Fotos") == 0) CHECK(folder == 1);
  }
  CHECK(names.count("notas.txt") == 1 && names.count("Fotos") == 1);

  // A long folder comes in pieces, whole names each.
  ::mkdir(SD.host("/Muitos").c_str(), 0755);
  for (int i = 0; i < 300; ++i) putOnCard(("/Muitos/arquivo com um nome comprido número " + std::to_string(i) + ".txt").c_str(), "");
  size_t total = 0;
  const auto pieces = rig.ask(Type::kList, 4, "/Muitos");
  CHECK(pieces.size() > 1);
  for (size_t i = 0; i < pieces.size(); ++i) {
    Reader p = pieces[i].reader();
    CHECK(p.u8() == (i + 1 == pieces.size() ? 1 : 0));
    while (p.left() > 0) {
      char name[256];
      p.u8();
      p.u32();
      p.u32();
      CHECK(p.text(p.u8(), name, sizeof(name)));
      ++total;
    }
  }
  CHECK(total == 300);

  for (const char* bad : {"", "notas.txt", "/../etc", "/a//b", "/a/", "/con:1", "/T-EMBED-AI/../x", "/a/."}) {
    rig.expect(Type::kList, bad, Type::kError, static_cast<int>(Error::kBadRequest));
    rig.expect(Type::kDelete, bad, Type::kError, static_cast<int>(Error::kBadRequest));
  }
  rig.expect(Type::kList, std::string("/a\0b", 4), Type::kError, static_cast<int>(Error::kBadRequest));
  rig.expect(Type::kList, "/nada", Type::kError, static_cast<int>(Error::kNotFound));

  rig.expect(Type::kMakeFolder, "/Nova", Type::kOk);
  rig.expect(Type::kMakeFolder, "/Nova", Type::kError, static_cast<int>(Error::kExists));
  rig.expect(Type::kRename, str16("/notas.txt") + str16("/Nova/Notas 2.txt"), Type::kOk);
  CHECK(cardText("/Nova/Notas 2.txt") == "oi" && cardText("/notas.txt") == "<não existe>");
  rig.expect(Type::kRename, str16("/Nova") + str16("/Nova/dentro"), Type::kError, static_cast<int>(Error::kBadRequest));
  rig.expect(Type::kRename, str16("/T-EMBED-AI") + str16("/x"), Type::kError, static_cast<int>(Error::kDenied));
  rig.board.editing = "/Nova/Notas 2.txt";
  rig.expect(Type::kDelete, "/Nova/Notas 2.txt", Type::kError, static_cast<int>(Error::kDenied));
  rig.board.editing = "";
  rig.expect(Type::kDelete, "/T-EMBED-AI", Type::kError, static_cast<int>(Error::kDenied));
  rig.expect(Type::kDelete, "/Muitos", Type::kOk);
  CHECK(!SD.exists("/Muitos"));
  rig.expect(Type::kDelete, "/Muitos", Type::kError, static_cast<int>(Error::kNotFound));
}

void testGet() {
  Rig rig;
  rig.connect();
  const std::string content = noise(100001, 1);
  putOnCard("/foto.jpg", content);
  putOnCard("/vazio", "");
  for (uint32_t offset : {0u, 50000u, 100001u}) {
    const auto m = rig.ask(Type::kGet, 5, le32(offset) + "/foto.jpg");
    CHECK(m.front().type == Type::kGetStart && m.front().reader().u32() == content.size());
    std::string got;
    for (size_t i = 1; i + 1 < m.size(); ++i) {
      CHECK(m[i].type == Type::kGetData && m[i].id == 5 && m[i].body.size() <= 982);
      got += m[i].body;
    }
    CHECK(got == content.substr(offset));
    CHECK(m.back().type == Type::kGetEnd && m.back().reader().u32() == crcOf(got));
  }
  CHECK(rig.ask(Type::kGet, 5, le32(0) + "/vazio").size() == 2);
  rig.expect(Type::kGet, le32(5) + "/vazio", Type::kError, static_cast<int>(Error::kNotFound));
  rig.expect(Type::kGet, le32(0) + "/", Type::kError, static_cast<int>(Error::kNotFound));

  // Cancelled half-way: it stops, and the next one works.
  rig.pipe.say(Type::kGet, 6, le32(0) + "/foto.jpg");
  for (int i = 0; i < 10; ++i) rig.session->work();
  rig.pipe.say(Type::kCancel, 0);
  rig.run();
  CHECK(rig.pipe.heard().back().type == Type::kGetData);
  CHECK(rig.ask(Type::kGet, 5, le32(0) + "/foto.jpg").back().type == Type::kGetEnd);
}

std::string put(uint32_t token, uint32_t size, PutMode mode, const char* path) {
  return le32(token) + le32(size) + std::string(1, static_cast<char>(mode)) + path;
}

void sendBody(Rig& rig, const std::string& content, size_t from, size_t to) {
  for (size_t at = from; at < to; at += 900) {
    rig.pipe.say(Type::kPutData, 0, content.substr(at, min<size_t>(900, to - at)));
    rig.session->work();
  }
  rig.run();
}

void testPut() {
  Rig rig;
  rig.connect();
  const std::string content = noise(70000, 2);
  auto m = rig.ask(Type::kPut, 8, put(1, 70000, PutMode::kNew, "/enviado.bin"));
  CHECK(m.size() == 1 && m[0].type == Type::kPutReady && m[0].reader().u32() == 0);
  sendBody(rig, content, 0, content.size());
  m = rig.pipe.heard();
  CHECK(!m.empty() && m.back().type == Type::kPutAck && m.back().reader().u32() == 70000);
  // Never more than the window without a confirmation.
  uint32_t last = 0;
  for (const Message& ack : m) {
    const uint32_t at = ack.reader().u32();
    CHECK(at - last <= 16384 / 2);
    last = at;
  }
  m = rig.ask(Type::kPutEnd, 8, le32(crcOf(content)));
  CHECK(m.size() == 1 && m[0].type == Type::kPutDone && m[0].body == "/enviado.bin");
  CHECK(cardText("/enviado.bin") == content && !SD.exists("/T-EMBED-AI/TEMP/celular.part"));

  rig.expect(Type::kPut, put(2, 3, PutMode::kNew, "/enviado.bin"), Type::kError, static_cast<int>(Error::kExists));
  rig.expect(Type::kPut, put(2, 3, PutMode::kReplace, "/Fotos"), Type::kError, static_cast<int>(Error::kExists));
  rig.expect(Type::kPut, put(2, 3, PutMode::kNew, "/nada/x"), Type::kError, static_cast<int>(Error::kNotFound));

  // Replace and keep both.
  rig.ask(Type::kPut, 8, put(3, 3, PutMode::kReplace, "/enviado.bin"));
  sendBody(rig, "abc", 0, 3);
  CHECK(rig.ask(Type::kPutEnd, 8, le32(crcOf("abc"))).back().type == Type::kPutDone);
  CHECK(cardText("/enviado.bin") == "abc");
  rig.ask(Type::kPut, 8, put(4, 0, PutMode::kKeepBoth, "/enviado.bin"));
  m = rig.ask(Type::kPutEnd, 8, le32(0));
  CHECK(m.back().type == Type::kPutDone && m.back().body == "/enviado (2).bin" && cardText("/enviado (2).bin").empty());

  // A wrong sum leaves the old file alone.
  rig.ask(Type::kPut, 8, put(5, 3, PutMode::kReplace, "/enviado.bin"));
  sendBody(rig, "xyz", 0, 3);
  m = rig.ask(Type::kPutEnd, 8, le32(1));
  CHECK(m.back().type == Type::kError && m.back().body[0] == static_cast<char>(Error::kDamaged));
  CHECK(cardText("/enviado.bin") == "abc" && !SD.exists("/T-EMBED-AI/TEMP/celular.part"));

  // The connection drops half-way and the next one goes on from there.
  rig.ask(Type::kPut, 8, put(6, 70000, PutMode::kReplace, "/enviado.bin"));
  sendBody(rig, content, 0, 31000);
  rig.connect();
  m = rig.ask(Type::kPut, 8, put(6, 70000, PutMode::kReplace, "/enviado.bin"));
  CHECK(m.back().type == Type::kPutReady);
  const uint32_t from = m.back().reader().u32();
  CHECK(from == 31000);
  sendBody(rig, content, from, content.size());
  CHECK(rig.ask(Type::kPutEnd, 8, le32(crcOf(content))).back().type == Type::kPutDone);
  CHECK(cardText("/enviado.bin") == content);

  // Cancelled: nothing stays, late data is ignored.
  rig.ask(Type::kPut, 8, put(7, 5000, PutMode::kNew, "/cancelado"));
  sendBody(rig, content, 0, 2000);
  rig.pipe.heard();
  rig.ask(Type::kCancel, 0, "");
  sendBody(rig, content, 2000, 5000);
  CHECK(rig.pipe.heard().empty() && !SD.exists("/cancelado") && !SD.exists("/T-EMBED-AI/TEMP/celular.part"));
  // More than announced.
  rig.ask(Type::kPut, 8, put(8, 10, PutMode::kNew, "/demais"));
  sendBody(rig, content, 0, 900);
  CHECK(rig.pipe.heard().back().type == Type::kError && !SD.exists("/demais"));
}

void testScreen() {
  Rig rig;
  rig.connect();
  std::vector<uint16_t> shown(320 * 170, 0xABCD);
  std::string coded;
  uint8_t last = 0;
  const auto draw = [&](const std::vector<Message>& all) {
    int frames = 0;
    for (const Message& m : all) {
      if (m.type != Type::kFrame) continue;
      coded += m.body.substr(2);
      if ((m.body[1] & kFrameLast) == 0) continue;
      if ((m.body[1] & kFrameKey) != 0) std::fill(shown.begin(), shown.end(), 0);
      CHECK(screencodec::decode(reinterpret_cast<const uint8_t*>(coded.data()), coded.size(), shown.data(), 320, 170));
      coded.clear();
      last = static_cast<uint8_t>(m.body[0]);
      ++frames;
    }
    return frames;
  };
  for (size_t i = 0; i < rig.board.screen.size(); ++i) rig.board.screen[i] = static_cast<uint16_t>(i / 7 * 31);
  auto m = rig.ask(Type::kScreen, 2, std::string(1, 16));
  CHECK(m.front().type == Type::kOk && draw(m) == 1 && shown == rig.board.screen);
  // Two frames ahead of the phone at most.
  int sent = 1;
  for (int i = 0; i < 5; ++i) {
    rig.board.screen[i * 1000 + 5] ^= 0x1111;
    rig.board.ready = true;
    clockMs += 20;
    rig.run();
    sent += draw(rig.pipe.heard());
  }
  CHECK(sent == 2);
  // Once it confirms, the next frame brings everything it missed.
  for (int i = 0; i < 3; ++i) {
    rig.board.ready = true;
    clockMs += 20;
    draw(rig.ask(Type::kScreenAck, 0, std::string(1, static_cast<char>(last))));
  }
  CHECK(shown == rig.board.screen);
  // Asking again starts over, and stopping stops.
  rig.board.ready = true;
  CHECK(draw(rig.ask(Type::kScreen, 2, std::string(1, 16))) == 1 && shown == rig.board.screen && rig.board.watching);
  rig.ask(Type::kScreen, 2, std::string(1, 0));
  CHECK(!rig.board.watching);
}

// Random bytes and random requests: no crash, no way out of the card.
void testNoise() {
  Rig rig;
  std::mt19937 random(11);
  for (int round = 0; round < 400; ++round) {
    rig.connect();
    for (int i = 0; i < 30; ++i) {
      const uint8_t type = static_cast<uint8_t>(random() % 0x28);
      if (type == static_cast<uint8_t>(Type::kDelete)) continue;
      rig.pipe.say(static_cast<Type>(type), static_cast<uint8_t>(random()), noise(random() % 60, random()));
    }
    if (round % 4 == 0) rig.pipe.incoming += noise(200, random());
    rig.run();
  }
}

}  // namespace

int main() {
  char folder[] = "/tmp/t-embed-phone-XXXXXX";
  SD.root = mkdtemp(folder);
  SD.mkdir("/T-EMBED-AI");
  SD.mkdir("/T-EMBED-AI/TEMP");
  SD.mkdir("/T-EMBED-AI/CONFIG");
  testCodec();
  testBasics();
  testFiles();
  testGet();
  testPut();
  testScreen();
  testNoise();
  CHECK(locks == 0);
  printf("Celular (sessão e tela): %d verificações OK\n", checks);
  return system((std::string("rm -r ") + folder).c_str()) == 0 ? 0 : 1;
}
