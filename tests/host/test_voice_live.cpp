// Voice protocols: queue, base64, streaming JSON, WebSocket frames, gain,
// text to be spoken, and a whole LiveSession against a scripted server.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "voice/Codec.h"
#include "voice/LiveSession.h"
#include "voice/PcmRing.h"

using namespace voice;

#define CHECK(x)                                               \
  do {                                                         \
    if (!(x)) {                                                \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #x);           \
      return 1;                                                \
    }                                                          \
  } while (0)

namespace {
std::mt19937 rng(7);

struct Recorder : JsonStream::Handler {
  std::map<std::string, std::string> strings;
  std::map<std::string, std::string> literals;
  std::vector<std::string> objects;
  void onString(const char* path, const char* text, size_t length, bool last) override {
    strings[path].append(text, length);
    if (last) strings[path] += "|";
  }
  void onLiteral(const char* path, const char* text) override { literals[path] = text; }
  void onObject(const char* path) override { objects.push_back(path); }
};

int testRing() {
  uint8_t memory[16];
  PcmRing ring;
  ring.attach(memory, sizeof(memory));
  uint8_t in = 0, out = 0;
  for (int i = 0; i < 5000; ++i) {
    uint8_t data[16];
    const size_t n = rng() % 17;
    for (size_t k = 0; k < n; ++k) data[k] = static_cast<uint8_t>(in + k);
    in = static_cast<uint8_t>(in + ring.write(data, n));
    const size_t m = ring.read(data, rng() % 17);
    for (size_t k = 0; k < m; ++k) CHECK(data[k] == out++);
  }
  while (ring.available() > 0) ring.read(memory + 0, 0), ring.drop();
  ring.write("abcdef", 6);
  char text[16];
  CHECK(ring.read(text, 2) == 2);
  ring.cut();  // interrupted: the rest of the old answer goes
  CHECK(ring.available() == 0);
  ring.write("xy", 2);
  CHECK(ring.available() == 2 && ring.read(text, 16) == 2 && text[0] == 'x' && text[1] == 'y');
  CHECK(ring.room() == 16);
  return 0;
}

int testBase64() {
  for (size_t n = 0; n < 200; ++n) {
    std::vector<uint8_t> data(n);
    for (auto& b : data) b = static_cast<uint8_t>(rng());
    PString text;
    appendBase64(text, data.data(), n);
    CHECK(text.size() == (n + 2) / 3 * 4);
    // In pieces of any size, with the padded group at the end: a sample lost
    // there would click at every packet.
    std::vector<uint8_t> back;
    Base64Decoder decoder;
    for (size_t i = 0; i < text.size();) {
      const size_t take = std::min<size_t>(1 + rng() % 9, text.size() - i);
      uint8_t out[16];
      const size_t got = decoder.feed(text.data() + i, take, out);
      back.insert(back.end(), out, out + got);
      i += take;
    }
    CHECK(back == data);
  }
  return 0;
}

int testJson() {
  const std::string text =
      "data: {\"serverContent\":{\"modelTurn\":{\"parts\":[{\"text\":\"a\\u00e7\\u00e3o \\ud83d\\ude00 \\\"x\\\"\\n\"},"
      "{\"inlineData\":{\"mimeType\":\"audio/pcm\",\"data\":\"QUJD\"}}]},\"turnComplete\":true, \"n\" : -1.5e+3 },"
      "\"usage\":{\"a\":[[1,2],{\"b\":null}]},\"goAway\":{\"timeLeft\":\"50s\"}}\r\n\r\ndata: {\"setupComplete\":{}}\n\n";
  for (size_t step = 1; step < 40; ++step) {
    Recorder r;
    JsonStream json(r);
    for (size_t i = 0; i < text.size(); i += step) json.feed(text.data() + i, std::min(step, text.size() - i));
    CHECK(r.strings["serverContent.modelTurn.parts.text"] == "ação \xF0\x9F\x98\x80 \"x\"\n|");
    CHECK(r.strings["serverContent.modelTurn.parts.inlineData.data"] == "QUJD|");
    CHECK(r.literals["serverContent.turnComplete"] == "true");
    CHECK(r.literals["serverContent.n"] == "-1.5e+3");
    CHECK(r.literals["usage.a"] == "2" && r.literals["usage.a.b"] == "null");
    CHECK(r.strings["goAway.timeLeft"] == "50s|");
    CHECK(r.objects.back() == "setupComplete");
  }
  // Rubbish and very deep or long input never overruns.
  Recorder r;
  JsonStream json(r);
  for (int i = 0; i < 300; ++i) json.feed("{\"abcdefghij\":[", 15);
  const char alphabet[] = "{}[]\",:\\u0aZ1t ";
  for (int i = 0; i < 200000; ++i) json.feed(&alphabet[rng() % (sizeof(alphabet) - 1)], 1);
  return 0;
}

struct Frames : ws::Reader::Handler {
  std::string data;
  std::vector<std::string> messages;
  std::string control;
  void onData(const char* d, size_t n) override { data.append(d, n); }
  void onMessageEnd() override {
    messages.push_back(data);
    data.clear();
  }
  void onControl(uint8_t op, const uint8_t* p, size_t n) override {
    control += static_cast<char>('0' + op);
    control.append(reinterpret_cast<const char*>(p), n);
  }
};

std::string serverFrame(uint8_t first, const std::string& payload) {
  std::string out(1, static_cast<char>(first));
  if (payload.size() < 126) {
    out += static_cast<char>(payload.size());
  } else if (payload.size() < 65536) {
    out += static_cast<char>(126);
    out += static_cast<char>(payload.size() >> 8);
    out += static_cast<char>(payload.size());
  } else {
    out += static_cast<char>(127);
    for (int s = 56; s >= 0; s -= 8) out += static_cast<char>(static_cast<uint64_t>(payload.size()) >> s);
  }
  return out + payload;
}

int testFrames() {
  const std::string big(70000, 'b'), medium(300, 'm');
  const std::string wire = serverFrame(0x01, "par") + serverFrame(0x89, "oi") + serverFrame(0x80, "te") +
                           serverFrame(0x82, medium) + serverFrame(0x81, big) + serverFrame(0x81, "") +
                           serverFrame(0x88, "\x03\xE8 fim");
  for (size_t step : {size_t(1), size_t(7), size_t(1000), wire.size()}) {
    Frames f;
    ws::Reader reader(f);
    for (size_t i = 0; i < wire.size(); i += step) {
      CHECK(reader.feed(reinterpret_cast<const uint8_t*>(wire.data()) + i, std::min(step, wire.size() - i)));
    }
    CHECK(f.messages.size() == 4 && f.messages[0] == "parte" && f.messages[1] == medium && f.messages[2] == big &&
          f.messages[3].empty());
    CHECK(f.control == "9oi8\x03\xE8 fim");
  }
  Frames f;
  ws::Reader reader(f);
  const uint8_t masked[] = {0x81, 0x81, 0, 0, 0, 0, 'x'};
  CHECK(!reader.feed(masked, sizeof(masked)));
  return 0;
}

int testGain() {
  // Quiet speech becomes loud, loud speech stays, nothing wraps around, and
  // the hiss of a silent room is not blown up to speech level.
  for (int amplitude : {40, 1500, 6000, 32000}) {
    StreamGain gain;
    int peak = 0;
    for (int block = 0; block < 100; ++block) {
      int16_t s[512];
      for (int i = 0; i < 512; ++i) s[i] = static_cast<int16_t>(amplitude * std::sin((block * 512 + i) * 0.05));
      gain.process(s, 512);
      if (block > 50) {
        for (int16_t v : s) peak = std::max(peak, std::abs(static_cast<int>(v)));
      }
    }
    if (amplitude == 40) CHECK(peak < 1000);
    if (amplitude == 1500 || amplitude == 6000) CHECK(peak > 18000 && peak < 21000);
    if (amplitude == 32000) CHECK(peak >= 31900);
  }
  return 0;
}

std::string spoken(const char* text, size_t limit = 1000) {
  const PString out = speakable(text, strlen(text), limit);
  return std::string(out.data(), out.size());
}

int testSpeakable() {
  CHECK(spoken("## Título\n\n- **Um** e `dois`\n* três\n> nota") == "Título\nUm e dois\ntrês\nnota");
  CHECK(spoken("Veja [o site](https://a.b/c) ou https://x.y/z agora") == "Veja o site ou link agora");
  CHECK(spoken("Antes\n```python\nprint('*')\n```\nDepois") == "Antes\nO código está na tela.\nDepois");
  CHECK(spoken("```sem fim") == "O código está na tela.");
  CHECK(spoken("[1] fica, 2 - 1 também, snake_case idem") == "[1] fica, 2 - 1 também, snake_case idem");
  CHECK(spoken("Primeira frase. Segunda frase bem maior.", 25) == "Primeira frase.");
  const std::string cut = spoken("ãããããããããããããããã", 9);
  CHECK(cut == "ãããã");
  CHECK(spoken("").empty() && spoken("***").empty() && spoken("[").size() == 1);
  return 0;
}

// Plays the server: hands out frames at given moments, keeps what it is sent.
struct FakeServer : LiveTransport {
  struct Step {
    uint32_t at;
    std::string bytes;
  };
  std::vector<Step> steps;
  std::vector<std::string> received;
  uint32_t clock{0};
  size_t next{0};
  bool closeAtEnd{false};
  std::function<void()> tick;

  int read(uint8_t* buffer, size_t size, uint32_t waitMs) override {
    sleep(waitMs);
    if (next >= steps.size()) return closeAtEnd ? -1 : 0;
    Step& s = steps[next];
    if (clock < s.at) return 0;
    const size_t n = std::min(size, s.bytes.size());
    memcpy(buffer, s.bytes.data(), n);
    s.bytes.erase(0, n);
    if (s.bytes.empty()) ++next;
    return static_cast<int>(n);
  }
  bool write(const uint8_t* data, size_t length) override {
    size_t head = 2;
    size_t n = data[1] & 0x7F;
    if (n == 126) n = data[2] << 8 | data[3], head = 4;
    if ((data[1] & 0x80) == 0 || head + 4 + n != length) abort();
    std::string text;
    for (size_t i = 0; i < n; ++i) text += static_cast<char>(data[head + 4 + i] ^ data[head + (i & 3)]);
    received.push_back(std::string(1, static_cast<char>('0' + (data[0] & 15))) + text);
    return true;
  }
  uint32_t now() override { return clock; }
  void sleep(uint32_t ms) override {
    clock += ms;
    if (tick) tick();
  }
  uint32_t random() override { return static_cast<uint32_t>(rng()); }
};

std::string audio(size_t samples, int16_t value) {
  std::vector<int16_t> pcm(samples, value);
  PString text;
  appendBase64(text, reinterpret_cast<uint8_t*>(pcm.data()), samples * 2);
  return serverFrame(0x82, "{\"serverContent\":{\"modelTurn\":{\"parts\":[{\"inlineData\":{\"mimeType\":"
                           "\"audio/pcm;rate=24000\",\"data\":\"" + std::string(text.data(), text.size()) + "\"}}]}}}");
}
std::string say(const std::string& json) { return serverFrame(0x82, json); }

int testSession() {
  std::vector<uint8_t> speechMemory(1 << 14), micMemory(1 << 14);
  PcmRing speech;
  speech.attach(speechMemory.data(), speechMemory.size());
  LiveSession live(speech);
  live.begin(micMemory.data(), micMemory.size(), false);
  LiveConfig config;
  config.model = "gemini-3.8-live";
  config.voice = "Puck";
  config.system = "Diga \"oi\"\ne pronto";
  std::atomic<bool> cancel{false};

  FakeServer server;
  server.steps = {
      {100, say("{\"setupComplete\":{}}")},
      {110, say("{\"sessionResumptionUpdate\":{\"newHandle\":\"abc\",\"resumable\":true}}")},
      {800, say("{\"serverContent\":{\"inputTranscription\":{\"text\":\"Oi, \"}}}")},
      {820, say("{\"serverContent\":{\"inputTranscription\":{\"text\":\"tudo bem?\"}}}")},
      {830, say("{\"serverContent\":{\"outputTranscription\":{\"text\":\"Tudo!\"}}}")},
      {840, audio(30000, 111)},  // 60 KB through a 16 KB queue
      {850, say("{\"serverContent\":{\"generationComplete\":true}}")},
      {860, say("{\"serverContent\":{\"turnComplete\":true}}") + serverFrame(0x89, "ping")},
      {4000, audio(2000, 222)},
      {4100, say("{\"serverContent\":{\"interrupted\":true}}")},
      {4200, audio(500, 333)},
      {5000, audio(500, 444)},  // the person has skipped this answer by now
      {5100, say("{\"serverContent\":{\"turnComplete\":true}}")},
      {5200, audio(100, 555) + say("{\"serverContent\":{\"turnComplete\":true}}")},
      {6000, say("{\"goAway\":{\"timeLeft\":\"10s\"}}")},
  };
  std::map<int, int> heardSamples;
  PString heard, said;
  bool spoke = false, flushed = false, skipped = false;
  server.tick = [&]() {
    live.take(heard, said);
    if (live.ready() && !spoke) {
      std::vector<int16_t> mic(4000, 5);
      live.pushMic(mic.data(), mic.size());
      spoke = true;
    }
    if (spoke && !flushed && server.clock > 600) {
      live.endUtterance();
      flushed = true;
    }
    if (server.clock > 4105 && server.clock < 4190 && speech.available() > 0) heardSamples[-1]++;
    if (server.clock > 4300 && !skipped) {
      live.skipAnswer();
      skipped = true;
    }
    if (server.clock < 4000 || server.clock > 4900) {
      int16_t block[480];
      const size_t n = speech.read(block, sizeof(block)) / 2;
      for (size_t i = 0; i < n; ++i) ++heardSamples[block[i]];
    }
  };
  const LiveSession::End end = live.run(server, config, cancel);
  CHECK(end == LiveSession::End::kReconnect && live.canResume() && live.everReady());
  CHECK(heard == "Oi, tudo bem?" && said == "Tudo!");
  CHECK(heardSamples[111] == 30000);  // nothing lost behind the full queue
  CHECK(heardSamples[222] == 0 && heardSamples[333] == 0 && heardSamples[444] == 0 && heardSamples[-1] == 0);
  CHECK(heardSamples[555] == 100);
  CHECK(live.turns() == 4 && live.interruptions() == 1);

  // What went up: setup, two pieces of microphone + the rest, end of stream, pong.
  CHECK(server.received[0].find("1{\"setup\":{\"model\":\"models/gemini-3.8-live\"") == 0);
  CHECK(server.received[0].find("\"text\":\"Diga \\\"oi\\\"\\ne pronto\"") != std::string::npos);
  CHECK(server.received[0].find("\"sessionResumption\":{}") != std::string::npos);
  size_t sound = 0, ends = 0, pongs = 0;
  for (const std::string& m : server.received) {
    if (m.find("audio/pcm;rate=16000") != std::string::npos) ++sound;
    if (m == "1{\"realtimeInput\":{\"audioStreamEnd\":true}}") ++ends;
    if (m == ":ping") ++pongs;
  }
  CHECK(sound == 3 && ends == 1 && pongs == 1);

  // The next connection carries the handle; a refusal is explained.
  FakeServer second;
  second.steps = {{50, serverFrame(0x88, "\x03\xEF" "API key not valid. Please pass a valid API key.")}};
  live.begin(micMemory.data(), micMemory.size(), true);
  CHECK(live.run(second, config, cancel) == LiveSession::End::kClosed && !live.everReady());
  CHECK(second.received[0].find("\"sessionResumption\":{\"handle\":\"abc\"}") != std::string::npos);
  PString why;
  live.describe(why);
  CHECK(why.find("Chave do Google inválida") == 0 && !live.modelMissing());

  FakeServer third;
  third.steps = {{50, serverFrame(0x88, "\x03\xF0models/x is not found for API version v1beta")}};
  live.begin(micMemory.data(), micMemory.size(), false);
  live.run(third, config, cancel);
  CHECK(live.modelMissing() && !live.canResume());

  // Silence: a ping after 15 s, given up after 35 s; cancel says goodbye.
  FakeServer quiet;
  quiet.steps = {{10, say("{\"setupComplete\":{}}")}};
  CHECK(live.run(quiet, config, cancel) == LiveSession::End::kLost);
  CHECK(quiet.clock > 35000 && quiet.clock < 36000 && quiet.received.back() == "9");
  FakeServer bye;
  bye.steps = {{10, say("{\"setupComplete\":{}}")}};
  bye.tick = [&]() { cancel = bye.clock > 500; };
  CHECK(live.run(bye, config, cancel) == LiveSession::End::kCancelled && bye.received.back() == "8\x03\xE8");
  // Cancelled while the queue is full and nobody listens any more.
  cancel = false;
  FakeServer stuck;
  stuck.steps = {{10, say("{\"setupComplete\":{}}")}, {20, audio(60000, 1)}};
  stuck.tick = [&]() { cancel = stuck.clock > 900; };
  CHECK(live.run(stuck, config, cancel) == LiveSession::End::kCancelled && stuck.clock < 1500);
  return 0;
}

int testCalls() {
  std::vector<uint8_t> speechMemory(1 << 14), micMemory(1 << 14);
  PcmRing speech;
  speech.attach(speechMemory.data(), speechMemory.size());
  LiveSession live(speech);
  live.begin(micMemory.data(), micMemory.size(), false);
  LiveConfig config;
  config.model = "m";
  config.voice = "v";
  config.tools = "[{\"googleSearch\":{}}]";
  std::atomic<bool> cancel{false};

  // Two calls in one message, one argument full of traps; then goAway, which
  // waits for the results; then a call that is taken back.
  const std::string args = "{\"a\":\"} \\\" ] {\",\"b\":[1,{\"c\":\"\\u00e9\\\\\"}], \"d\" : {}}";
  FakeServer server;
  server.steps = {
      {100, say("{\"setupComplete\":{}}")},
      {200, say("{\"toolCall\":{\"functionCalls\":[{\"name\":\"leds\",\"args\":" + args +
                ",\"id\":\"id-1\"},{\"id\":\"id-2\",\"args\":{},\"name\":\"listar_lembretes\"},{\"id\":\"id-3\","
                "\"name\":\"sem_argumentos\"}]}}")},
      {300, say("{\"toolCall\":{\"functionCalls\":[{\"id\":\"id-4\",\"name\":\"x\",\"args\":{}}]}}")},
      {1000, say("{\"toolCallCancellation\":{\"ids\":[\"id-4\"]}}")},
      {1100, say("{\"toolCall\":{\"functionCalls\":[{\"id\":\"id-5\",\"name\":\"y\",\"args\":{\"z\":1}}]}}")},
      {1200, say("{\"goAway\":{}}")},
  };
  int step = 0;
  uint32_t ticket = 0;
  PVector<LiveCall> calls;
  server.tick = [&]() {
    if (step == 0 && server.clock > 210 && live.takeCalls(calls, ticket)) {
      if (calls.size() != 3 || calls[0].input != args.c_str() || calls[0].id != "id-1" || calls[0].name != "leds" ||
          calls[1].input != "{}" || calls[1].name != "listar_lembretes" || calls[2].id != "id-3") {
        abort();
      }
      PVector<LiveResult> results(2);
      results[0].id = "id-1", results[0].name = "leds", results[0].text = "Feito \"já\"\n";
      results[1].id = "id-2", results[1].name = "listar_lembretes", results[1].text = "não", results[1].failed = true;
      PVector<PString> before;
      before.push_back("{\"foto\":1}");
      live.answerCalls(ticket, results, std::move(before));
      step = 1;
    } else if (step == 1 && server.clock > 400 && live.takeCalls(calls, ticket)) {
      if (live.callsVoid(ticket)) abort();
      step = 2;
    } else if (step == 2 && server.clock > 1050) {
      if (!live.callsVoid(ticket)) abort();
      live.answerCalls(ticket, PVector<LiveResult>(1), PVector<PString>());  // too late: not sent
      step = 3;
    } else if (step == 3 && server.clock > 2000 && live.takeCalls(calls, ticket)) {
      PVector<LiveResult> results(1);
      results[0].id = "id-5", results[0].name = "y", results[0].text = "ok";
      live.answerCalls(ticket, results, PVector<PString>());
      step = 4;
    }
  };
  CHECK(live.run(server, config, cancel) == LiveSession::End::kReconnect && step == 4);
  CHECK(server.clock > 2000 && !live.callsWaiting() && live.callsVoid(ticket));
  CHECK(server.received[0].find("\"tools\":[{\"googleSearch\":{}}],\"realtimeInputConfig\"") != std::string::npos);
  CHECK(server.received.size() == 5);  // setup, picture, results, results, close
  CHECK(server.received[1] == "1{\"foto\":1}");
  CHECK(server.received[2] == "1{\"toolResponse\":{\"functionResponses\":[{\"id\":\"id-1\",\"name\":\"leds\",\"response\":{"
                              "\"result\":\"Feito \\\"já\\\"\\n\"}},{\"id\":\"id-2\",\"name\":\"listar_lembretes\",\"response\":{"
                              "\"error\":\"não\"}}]}}");
  CHECK(server.received[3].find("\"id\":\"id-5\"") != std::string::npos);

  // Byte by byte, and an object longer than the limit comes out cut.
  struct Catcher : JsonStream::Handler {
    JsonStream* json{nullptr};
    PString raw;
    int after{0};
    void onString(const char* path, const char*, size_t, bool last) override {
      if (last && strcmp(path, "fim") == 0) ++after;
    }
    void onLiteral(const char*, const char*) override {}
    void onObject(const char* path) override {
      if (strcmp(path, "o") == 0) json->capture(raw, 10);
    }
  } catcher;
  JsonStream json(catcher);
  catcher.json = &json;
  const std::string text = "{\"o\":{\"abc\":\"defghi}\"},\"fim\":\"x\"}";
  for (char c : text) json.feed(&c, 1);
  CHECK(catcher.raw == "{\"abc\":\"de" && catcher.after == 1);
  return 0;
}

int testWav() {
  std::vector<uint8_t> memory(1 << 12);
  PcmRing ring;
  ring.attach(memory.data(), memory.size());
  SpeechSink sink(ring);
  sink.begin();
  std::vector<uint8_t> wav(44 + 200, 9);
  memcpy(wav.data(), "RIFF", 4);
  PString text;
  appendBase64(text, wav.data(), wav.size());
  sink.feed(text.data(), text.size(), true, []() { return true; });
  CHECK(sink.total() == 200 && ring.available() == 200);
  return 0;
}
}  // namespace

int main() {
  if (testRing() || testBase64() || testJson() || testFrames() || testGain() || testSpeakable() || testWav() ||
      testSession() || testCalls()) {
    return 1;
  }
  printf("voice live: ok\n");
  return 0;
}
