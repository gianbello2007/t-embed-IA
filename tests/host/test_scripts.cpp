// Host tests: the real MicroPython and QuickJS engines of the script runner,
// driven through script_host_t by a test host that keeps the "MicroSD" in a
// temporary folder and uses the firmware's ScriptSandbox for every path.
//
// The engines come from tools/runtimes/fetch.sh (lib/micropython,
// lib/quickjs); tests/host/run.sh builds this file only when they are there.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "script/ScriptApi.h"
#include "script/ScriptSandbox.h"

namespace fsys = std::filesystem;
using Clock = std::chrono::steady_clock;

static int g_failures = 0;
#define CHECK(cond)                                                                 \
  do {                                                                              \
    if (!(cond)) {                                                                  \
      std::fprintf(stderr, "%s:%d: falhou: %s\n", __FILE__, __LINE__, #cond);       \
      ++g_failures;                                                                 \
    }                                                                               \
  } while (0)

static const char* kPyFolder = "/T-EMBED-AI/SCRIPTS/PYTHON";
static const char* kJsFolder = "/T-EMBED-AI/SCRIPTS/JAVASCRIPT";
static std::string g_card;  // host folder that plays the MicroSD

struct Options {
  int perms = SCRIPT_PERM_READ;
  size_t heap = 1024 * 1024;
  int stopAfterMs = -1;  // the user presses stop
  int limitMs = -1;      // time limit
  std::deque<std::string> answers;  // input(); "\x18" cancels
  const char* folder = nullptr;
  const char* name = nullptr;
};

struct Host {
  Options opt;
  ScriptSandbox sandbox;
  std::string out;
  std::string err;
  std::vector<std::string> prompts;
  Clock::time_point start;
  std::array<std::array<int, 3>, 8> leds{};
  int ledCalls = 0;
  size_t live = 0;  // bytes allocated through the host and not freed
};

static Host* H(void* ctx) { return static_cast<Host*>(ctx); }
static std::string hostPath(const PString& card) { return g_card + std::string(card.c_str()); }

// ---------------------------------------------------------------- host side

static void* hAlloc(void* ctx, size_t size) {
  auto* block = static_cast<size_t*>(std::malloc(size + sizeof(size_t) * 2));
  if (block == nullptr) return nullptr;
  block[0] = size;
  H(ctx)->live += size;
  return block + 2;
}
static void hFree(void* ctx, void* ptr) {
  if (ptr == nullptr) return;
  auto* block = static_cast<size_t*>(ptr) - 2;
  H(ctx)->live -= block[0];
  std::free(block);
}
static void* hRealloc(void* ctx, void* ptr, size_t size) {
  if (ptr == nullptr) return hAlloc(ctx, size);
  auto* block = static_cast<size_t*>(ptr) - 2;
  const size_t old = block[0];
  auto* grown = static_cast<size_t*>(std::realloc(block, size + sizeof(size_t) * 2));
  if (grown == nullptr) return nullptr;
  grown[0] = size;
  H(ctx)->live = H(ctx)->live - old + size;
  return grown + 2;
}
static void hWrite(void* ctx, int stream, const char* data, size_t len) {
  (stream == SCRIPT_ERR ? H(ctx)->err : H(ctx)->out).append(data, len);
}
static int hPoll(void* ctx) {
  Host* h = H(ctx);
  const long ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - h->start).count();
  if (h->opt.stopAfterMs >= 0 && ms >= h->opt.stopAfterMs) return SCRIPT_STOP;
  if (h->opt.limitMs >= 0 && ms >= h->opt.limitMs) return SCRIPT_TIME_UP;
  return SCRIPT_RUN;
}
static int hReadLine(void* ctx, const char* prompt, char* out, size_t cap) {
  Host* h = H(ctx);
  h->prompts.emplace_back(prompt);
  if (h->opt.answers.empty() || h->opt.answers.front() == "\x18") {
    if (!h->opt.answers.empty()) h->opt.answers.pop_front();
    out[0] = '\0';
    return -1;
  }
  std::string answer = h->opt.answers.front();
  h->opt.answers.pop_front();
  if (answer.size() >= cap) answer.resize(cap - 1);
  std::memcpy(out, answer.c_str(), answer.size() + 1);
  return static_cast<int>(answer.size());
}
static void hSleep(void* ctx, uint32_t ms) {
  const auto until = Clock::now() + std::chrono::milliseconds(ms);
  while (Clock::now() < until && hPoll(ctx) == SCRIPT_RUN) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}
static uint32_t hTicks(void* ctx) {
  return static_cast<uint32_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - H(ctx)->start).count());
}
static uint32_t hRandom(void*) { return static_cast<uint32_t>(std::rand()) * 2654435761u; }
static int hPermissions(void* ctx) { return H(ctx)->opt.perms; }

static int statCard(const PString& card, int* isDir, uint32_t* size) {
  struct stat st {};
  if (::stat(hostPath(card).c_str(), &st) != 0) return SCRIPT_FS_NOT_FOUND;
  if (isDir != nullptr) *isDir = S_ISDIR(st.st_mode) ? 1 : 0;
  if (size != nullptr) *size = S_ISDIR(st.st_mode) ? 0 : static_cast<uint32_t>(st.st_size);
  return SCRIPT_FS_OK;
}
static int readCard(const PString& card, char* buf, size_t cap, size_t* len) {
  int isDir = 0;
  uint32_t size = 0;
  const int rc = statCard(card, &isDir, &size);
  if (rc != SCRIPT_FS_OK) return rc;
  if (isDir) return SCRIPT_FS_IS_DIR;
  if (size > cap) return SCRIPT_FS_TOO_BIG;
  std::ifstream in(hostPath(card), std::ios::binary);
  in.read(buf, size);
  *len = static_cast<size_t>(in.gcount());
  return SCRIPT_FS_OK;
}
static int hStat(void* ctx, const char* path, int* isDir, uint32_t* size) {
  PString card;
  const int rc = H(ctx)->sandbox.resolve(path, false, card);
  return rc != SCRIPT_FS_OK ? rc : statCard(card, isDir, size);
}
static int hRead(void* ctx, const char* path, char* buf, size_t cap, size_t* len) {
  PString card;
  const int rc = H(ctx)->sandbox.resolve(path, false, card);
  return rc != SCRIPT_FS_OK ? rc : readCard(card, buf, cap, len);
}
static int hWriteFile(void* ctx, const char* path, const char* data, size_t len, int append) {
  PString card;
  const int rc = H(ctx)->sandbox.resolve(path, true, card);
  if (rc != SCRIPT_FS_OK) return rc;
  int isDir = 0;
  if (statCard(card, &isDir, nullptr) == SCRIPT_FS_OK && isDir) return SCRIPT_FS_IS_DIR;
  std::ofstream f(hostPath(card), append ? std::ios::binary | std::ios::app : std::ios::binary | std::ios::trunc);
  if (!f) return SCRIPT_FS_IO;
  f.write(data, static_cast<std::streamsize>(len));
  return f ? SCRIPT_FS_OK : SCRIPT_FS_IO;
}
static int hRemove(void* ctx, const char* path) {
  PString card;
  const int rc = H(ctx)->sandbox.resolve(path, true, card);
  if (rc != SCRIPT_FS_OK) return rc;
  std::error_code ec;
  if (!fsys::exists(hostPath(card), ec)) return SCRIPT_FS_NOT_FOUND;
  return fsys::remove(hostPath(card), ec) ? SCRIPT_FS_OK : SCRIPT_FS_IO;
}
static int hMkdir(void* ctx, const char* path) {
  PString card;
  const int rc = H(ctx)->sandbox.resolve(path, true, card);
  if (rc != SCRIPT_FS_OK) return rc;
  std::error_code ec;
  return fsys::create_directory(hostPath(card), ec) ? SCRIPT_FS_OK : SCRIPT_FS_IO;
}
static int hList(void* ctx, const char* path, script_list_fn emit, void* user) {
  PString card;
  const int rc = H(ctx)->sandbox.resolve(path, false, card);
  if (rc != SCRIPT_FS_OK) return rc;
  int isDir = 0;
  if (statCard(card, &isDir, nullptr) != SCRIPT_FS_OK) return SCRIPT_FS_NOT_FOUND;
  if (!isDir) return SCRIPT_FS_INVALID;
  std::vector<std::string> names;
  for (const auto& entry : fsys::directory_iterator(hostPath(card))) names.push_back(entry.path().filename().string());
  std::sort(names.begin(), names.end());
  for (const auto& name : names) {
    const bool dir = fsys::is_directory(hostPath(card) + "/" + name);
    emit(user, name.c_str(), dir ? 1 : 0, dir ? 0 : static_cast<uint32_t>(fsys::file_size(hostPath(card) + "/" + name)));
  }
  return SCRIPT_FS_OK;
}
static int hImportStat(void* ctx, const char* path, int* isDir) {
  PString card;
  const int rc = H(ctx)->sandbox.resolveImport(path, card);
  return rc != SCRIPT_FS_OK ? rc : statCard(card, isDir, nullptr);
}
static int hImportRead(void* ctx, const char* path, char* buf, size_t cap, size_t* len) {
  PString card;
  const int rc = H(ctx)->sandbox.resolveImport(path, card);
  return rc != SCRIPT_FS_OK ? rc : readCard(card, buf, cap, len);
}
static int hLedCount(void*) { return 8; }
static int hLedSet(void* ctx, int index, uint8_t r, uint8_t g, uint8_t b) {
  Host* h = H(ctx);
  if ((h->opt.perms & SCRIPT_PERM_LEDS) == 0) return SCRIPT_FS_DENIED;
  if (index < -1 || index >= 8) return SCRIPT_FS_INVALID;
  for (int i = 0; i < 8; ++i) {
    if (index < 0 || index == i) h->leds[i] = {r, g, b};
  }
  ++h->ledCalls;
  return SCRIPT_FS_OK;
}

// ---------------------------------------------------------------- running

struct Result {
  script_result_t r{};
  std::string out;
  std::string err;
  std::vector<std::string> prompts;
  std::array<std::array<int, 3>, 8> leds{};
  int ledCalls = 0;
  long ms = 0;
};

static Result run(bool python, const std::string& source, Options opt = Options()) {
  Host host;
  host.opt = std::move(opt);
  const char* folder = host.opt.folder != nullptr ? host.opt.folder : (python ? kPyFolder : kJsFolder);
  ScriptSandbox::Files files = ScriptSandbox::Files::kNone;
  if (host.opt.perms & SCRIPT_PERM_WRITE) {
    files = ScriptSandbox::Files::kReadWrite;
  } else if (host.opt.perms & SCRIPT_PERM_READ) {
    files = ScriptSandbox::Files::kRead;
  }
  host.sandbox.configure(folder, python ? kPyFolder : kJsFolder, files);

  script_host_t api{};
  api.ctx = &host;
  api.alloc = hAlloc;
  api.realloc = hRealloc;
  api.free = hFree;
  api.write = hWrite;
  api.read_line = hReadLine;
  api.poll = hPoll;
  api.sleep_ms = hSleep;
  api.ticks_ms = hTicks;
  api.random = hRandom;
  api.permissions = hPermissions;
  api.file_stat = hStat;
  api.file_read = hRead;
  api.file_write = hWriteFile;
  api.file_remove = hRemove;
  api.file_mkdir = hMkdir;
  api.file_list = hList;
  api.import_stat = hImportStat;
  api.import_read = hImportRead;
  api.led_count = hLedCount;
  api.led_set = hLedSet;

  // Not NUL-terminated on purpose: the engines must not rely on it.
  std::vector<char> text(source.begin(), source.end());
  text.push_back('#');
  script_run_t job{};
  job.source = text.data();
  job.length = source.size();
  job.name = host.opt.name != nullptr ? host.opt.name : (python ? "main.py" : "main.js");
  job.heap_bytes = host.opt.heap;
  job.stack_bytes = 256 * 1024;
  job.host = &api;

  Result result;
  host.start = Clock::now();
  if (python) {
    script_python_run(&job, &result.r);
  } else {
    script_js_run(&job, &result.r);
  }
  result.ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - host.start).count();
  result.out = host.out;
  result.err = host.err;
  result.prompts = host.prompts;
  result.leds = host.leds;
  result.ledCalls = host.ledCalls;
  CHECK(host.live == 0);  // everything the engine took is given back
  return result;
}

static Result py(const std::string& source, Options opt = Options()) { return run(true, source, std::move(opt)); }
static Result js(const std::string& source, Options opt = Options()) { return run(false, source, std::move(opt)); }

static bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

static void dump(const char* what, const Result& r) {
  std::fprintf(stderr, "--- %s: status=%d line=%d error=%s\nout:\n%s\nerr:\n%s\n", what, r.r.status, r.r.error_line,
               r.r.error, r.out.c_str(), r.err.c_str());
}
#define EXPECT(what, cond, r) \
  do {                        \
    if (!(cond)) dump(what, r); \
    CHECK(cond);              \
  } while (0)

static void writeCard(const std::string& card, const std::string& text) {
  fsys::create_directories(fsys::path(g_card + card).parent_path());
  std::ofstream(g_card + card, std::ios::binary) << text;
}
static std::string readHost(const std::string& card) {
  std::ifstream in(g_card + card, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// ---------------------------------------------------------------- Python

static void testPython() {
  Result r = py("print('oi', 1 + 1)\nprint('acentuação: ç ã é')\n");
  EXPECT("py hello", r.r.status == SCRIPT_OK && r.out == "oi 2\nacentuação: ç ã é\n", r);
  CHECK(r.r.heap_peak > 0);

  r = py("x = 1\n\ndef f(:\n  pass\n");
  EXPECT("py syntax", r.r.status == SCRIPT_ERROR && has(r.r.error, "SyntaxError") && r.r.error_line == 3, r);

  r = py("x = 1\ny = x / 0\n");
  EXPECT("py exception", r.r.status == SCRIPT_ERROR && has(r.r.error, "ZeroDivisionError") && r.r.error_line == 2, r);
  CHECK(has(r.err, "Traceback") && has(r.err, "main.py"));

  r = py("def f():\n    return [][1]\n\nf()\n");
  EXPECT("py inner line", r.r.status == SCRIPT_ERROR && has(r.r.error, "IndexError") && r.r.error_line == 2, r);

  Options o;
  o.answers = {"Ana"};
  r = py("n = input('nome? ')\nprint('ola', n)\n", o);
  EXPECT("py input", r.r.status == SCRIPT_OK && r.out == "nome? Ana\nola Ana\n", r);
  CHECK(r.prompts.size() == 1 && r.prompts[0] == "nome? ");

  o = Options();
  o.answers = {"\x18"};
  r = py("try:\n    input('x')\nexcept EOFError:\n    print('cancelado')\n", o);
  EXPECT("py input cancel", r.r.status == SCRIPT_OK && has(r.out, "cancelado"), r);

  // Stop: not even a bare except can keep the script alive.
  o = Options();
  o.stopAfterMs = 150;
  r = py("while True:\n    try:\n        while True:\n            pass\n    except BaseException:\n        print('pegou')\n", o);
  EXPECT("py stop", r.r.status == SCRIPT_STOPPED && !has(r.out, "pegou") && r.ms < 2000, r);

  o = Options();
  o.stopAfterMs = 150;
  r = py("import time\ntime.sleep(30)\n", o);
  EXPECT("py stop sleep", r.r.status == SCRIPT_STOPPED && r.ms < 2000, r);

  o = Options();
  o.limitMs = 200;
  r = py("n = 0\nwhile True:\n    n += 1\n", o);
  EXPECT("py timeout", r.r.status == SCRIPT_TIMEOUT && r.ms < 2000, r);

  o = Options();
  o.limitMs = 200;
  r = py("def f(n):\n    return f(n + 1) if n < 50 else f(0)\nwhile True:\n    try:\n        f(0)\n    except Exception:\n        pass\n", o);
  EXPECT("py timeout deep", r.r.status == SCRIPT_TIMEOUT, r);

  o = Options();
  o.heap = 256 * 1024;
  r = py("x = []\nwhile True:\n    x.append(bytearray(10000))\n", o);
  EXPECT("py memory", r.r.status == SCRIPT_ERROR && has(r.r.error, "MemoryError"), r);

  r = py("def f(n):\n    return f(n + 1)\nf(0)\n");
  EXPECT("py recursion", r.r.status == SCRIPT_ERROR && has(r.r.error, "recursion"), r);

  r = py("import sys\nprint('antes')\nsys.exit()\nprint('depois')\n");
  EXPECT("py exit", r.r.status == SCRIPT_OK && r.out == "antes\n", r);
  r = py("import sys\nsys.exit('falhou aqui')\n");
  EXPECT("py exit msg", r.r.status == SCRIPT_ERROR && has(r.r.error, "falhou aqui"), r);
  r = py("import sys\nsys.exit(3)\n");
  EXPECT("py exit code", r.r.status == SCRIPT_ERROR && has(r.r.error, "3"), r);

  r = py("x = 2 ** 100\nprint(f'{x} {x % 7} {3.5:.2f} {\"a\" * 3}')\n");
  EXPECT("py fstring", r.r.status == SCRIPT_OK && r.out == "1267650600228229401496703205376 2 3.50 aaa\n", r);

  r = py("import json, re, random, math, collections, struct, heapq, binascii\n"
         "print(json.dumps({'a': [1, 2]}))\n"
         "print(json.loads('{\"b\": true}')['b'])\n"
         "print(re.match(r'(\\d+)-(\\d+)', '12-34').group(2))\n"
         "random.seed(1)\nv = random.randint(1, 6)\nprint(1 <= v <= 6)\n"
         "print(math.sqrt(16), math.pi > 3)\n"
         "print(collections.OrderedDict([('z', 1)])['z'])\n"
         "print(struct.pack('<H', 513))\n"
         "h = [5, 1, 3]\nheapq.heapify(h)\nprint(heapq.heappop(h))\n"
         "print(binascii.hexlify(b'AB'))\n");
  EXPECT("py modules", r.r.status == SCRIPT_OK &&
                           r.out == "{\"a\": [1, 2]}\nTrue\n34\nTrue\n4.0 True\n1\nb'\\x01\\x02'\n1\nb'4142'\n",
         r);

  r = py("import json\nprint(json.dumps({'b': 1, 'a': [1, {}]}, indent=2, sort_keys=True))\n"
         "print(json.dumps([1, 'x'], indent=None))\n");
  EXPECT("py json indent",
         r.r.status == SCRIPT_OK && r.out == "{\n  \"a\": [\n    1,\n    {}\n  ],\n  \"b\": 1\n}\n[1, \"x\"]\n", r);

  r = py("import time\nt = time.ticks_ms()\ntime.sleep_ms(60)\nd = time.ticks_diff(time.ticks_ms(), t)\n"
         "print(d >= 55, len(time.localtime()), type(time.time()).__name__)\n");
  EXPECT("py time", r.r.status == SCRIPT_OK && r.out == "True 8 float\n", r);

  r = py("import tembed\nprint(tembed.permissions())\n");
  EXPECT("py permissions", r.r.status == SCRIPT_OK && has(r.out, "'read': True") && has(r.out, "'write': False"), r);
}

static void testPythonFiles() {
  const std::string dir = std::string(kPyFolder) + "/app";
  fsys::create_directories(g_card + dir);
  writeCard(dir + "/dados.txt", "linha 1\nlinha 2\n");
  writeCard(std::string(kPyFolder) + "/segredo.txt", "fora");
  writeCard(dir + "/util.py", "def dobro(x):\n    return 2 * x\n");

  Options o;
  o.folder = dir.c_str();
  Result r = py("with open('dados.txt') as f:\n    print(f.readlines())\n"
                "import os\nprint(sorted(os.listdir()))\nprint(os.path.exists('nada.txt'), os.path.getsize('dados.txt'))\n",
                o);
  EXPECT("py read", r.r.status == SCRIPT_OK &&
                        r.out == "['linha 1\\n', 'linha 2\\n']\n['dados.txt', 'util.py']\nFalse 16\n",
         r);

  r = py("try:\n    open('novo.txt', 'w')\nexcept OSError as e:\n    print('negado', e)\n", o);
  EXPECT("py write denied", r.r.status == SCRIPT_OK && has(r.out, "negado"), r);
  CHECK(!fsys::exists(g_card + dir + "/novo.txt"));

  for (const char* path : {"../segredo.txt", "/T-EMBED-AI/CONFIG/ai.json", "../../PYTHON/segredo.txt"}) {
    r = py(std::string("try:\n    open('") + path + "').read()\n    print('leu')\nexcept OSError:\n    print('negado')\n", o);
    EXPECT("py escape", r.r.status == SCRIPT_OK && r.out == "negado\n", r);
  }

  // Imports from the script folder work even without the file permission.
  o.perms = 0;
  r = py("import util\nprint(util.dobro(21))\n", o);
  EXPECT("py import", r.r.status == SCRIPT_OK && r.out == "42\n", r);
  r = py("open('dados.txt')\n", o);
  EXPECT("py no perm", r.r.status == SCRIPT_ERROR && has(r.r.error, "OSError"), r);

  o.perms = SCRIPT_PERM_READ | SCRIPT_PERM_WRITE;
  r = py("with open('saida.txt', 'w') as f:\n    f.write('a\\n')\n"
         "with open('saida.txt', 'a') as f:\n    f.write('b\\n')\n"
         "print(open('saida.txt').read().split())\n"
         "import os, json\nos.mkdir('sub')\n"
         "with open('sub/d.json', 'w') as f:\n    json.dump({'n': 1}, f)\n"
         "with open('sub/d.json') as f:\n    print(json.load(f)['n'])\n"
         "with open('bin.dat', 'wb') as f:\n    f.write(bytes([0, 255]))\n"
         "print(open('bin.dat', 'rb').read())\n"
         "os.remove('bin.dat')\nprint(os.path.exists('bin.dat'))\n",
         o);
  EXPECT("py write", r.r.status == SCRIPT_OK && r.out == "['a', 'b']\n1\nb'\\x00\\xff'\nFalse\n", r);
  CHECK(readHost(dir + "/saida.txt") == "a\nb\n");

  // A file left open is still written when the script ends.
  r = py("f = open('aberto.txt', 'w')\nf.write('x' * 10)\n", o);
  EXPECT("py unclosed", r.r.status == SCRIPT_OK, r);
  CHECK(readHost(dir + "/aberto.txt") == "xxxxxxxxxx");

  // Never writes outside, whatever the permission.
  r = py("open('../fora.txt', 'w')\n", o);
  EXPECT("py write escape", r.r.status == SCRIPT_ERROR && has(r.r.error, "OSError"), r);
  CHECK(!fsys::exists(g_card + kPyFolder + "/fora.txt"));
}

static void testPythonLeds() {
  Result r = py("import tembed\ntembed.led(0, 255, 0, 0)\n");
  EXPECT("py leds denied", r.r.status == SCRIPT_ERROR && has(r.r.error, "LEDs"), r);
  CHECK(r.ledCalls == 0);

  Options o;
  o.perms = SCRIPT_PERM_LEDS;
  r = py("import tembed\nprint(tembed.led_count())\ntembed.leds(1, 2, 3)\ntembed.led(7, 200, 100, 50)\n", o);
  EXPECT("py leds", r.r.status == SCRIPT_OK && r.out == "8\n" && r.ledCalls == 2, r);
  CHECK((r.leds[0] == std::array<int, 3>{1, 2, 3}) && (r.leds[7] == std::array<int, 3>{200, 100, 50}));
  r = py("import tembed\ntembed.led(0, 300, 0, 0)\n", o);
  EXPECT("py led range", r.r.status == SCRIPT_ERROR && has(r.r.error, "ValueError"), r);
}

// ---------------------------------------------------------------- JavaScript

static void testJs() {
  Result r = js("console.log('oi', 1 + 1, {a: 1}, [1, 'x'], null, undefined, 2n ** 70n);\nprint('ç');\n");
  EXPECT("js hello",
         r.r.status == SCRIPT_OK && r.out == "oi 2 {\"a\":1} [1,\"x\"] null undefined 1180591620717411303424n\nç\n", r);
  CHECK(r.r.heap_peak > 0);

  r = js("console.error('ruim'); console.warn('cuidado');\n");
  EXPECT("js stderr", r.r.status == SCRIPT_OK && r.err == "ruim\ncuidado\n" && r.out.empty(), r);

  r = js("let x = 1;\nnull.foo;\n");
  EXPECT("js error", r.r.status == SCRIPT_ERROR && has(r.r.error, "TypeError") && r.r.error_line == 2, r);

  r = js("let a = 1;\nlet = ;\n");
  EXPECT("js syntax", r.r.status == SCRIPT_ERROR && has(r.r.error, "SyntaxError") && r.r.error_line == 2, r);

  r = js("function f() {\n  throw new Error('meu erro');\n}\nf();\n");
  EXPECT("js throw", r.r.status == SCRIPT_ERROR && has(r.r.error, "meu erro") && r.r.error_line == 2, r);

  Options o;
  o.answers = {"Ana"};
  r = js("const n = prompt('nome?');\nconsole.log('ola ' + n);\n", o);
  EXPECT("js prompt", r.r.status == SCRIPT_OK && r.out == "nome? Ana\nola Ana\n", r);
  o = Options();
  o.answers = {"\x18"};
  r = js("console.log(String(prompt('x')));\n", o);
  EXPECT("js prompt cancel", r.r.status == SCRIPT_OK && has(r.out, "null"), r);

  o = Options();
  o.stopAfterMs = 150;
  r = js("for (;;) { try { for (;;) {} } catch (e) { console.log('pegou'); } }\n", o);
  EXPECT("js stop", r.r.status == SCRIPT_STOPPED && !has(r.out, "pegou") && r.ms < 2000, r);

  o = Options();
  o.stopAfterMs = 150;
  r = js("sleep(30000);\n", o);
  EXPECT("js stop sleep", r.r.status == SCRIPT_STOPPED && r.ms < 2000, r);

  o = Options();
  o.limitMs = 200;
  r = js("let n = 0; for (;;) n++;\n", o);
  EXPECT("js timeout", r.r.status == SCRIPT_TIMEOUT && r.ms < 2000, r);

  o = Options();
  o.limitMs = 200;
  r = js("setInterval(() => {}, 10);\n", o);
  EXPECT("js timeout timers", r.r.status == SCRIPT_TIMEOUT, r);

  r = js("const a = []; for (;;) a.push(new Array(10000).fill(1));\n");
  EXPECT("js memory", r.r.status == SCRIPT_ERROR && has(r.r.error, "memory"), r);

  o = Options();
  o.stopAfterMs = 150;
  r = js("for (;;) { try { sleep(30000); } catch (e) { console.log('pegou'); } }\n", o);
  EXPECT("js stop sleep catch", r.r.status == SCRIPT_STOPPED && !has(r.out, "pegou") && r.ms < 2000, r);

  r = js("function f() { return f() + 1; }\nf();\n");
  EXPECT("js recursion", r.r.status == SCRIPT_ERROR && (has(r.r.error, "stack") || has(r.r.error, "Stack")), r);

  r = js("setTimeout(() => console.log('b'), 30);\nsetTimeout(() => console.log('a'), 10);\n"
         "Promise.resolve().then(() => console.log('p'));\nconsole.log('c');\n");
  EXPECT("js order", r.r.status == SCRIPT_OK && r.out == "c\np\na\nb\n", r);

  r = js("const espera = (ms) => new Promise((ok) => setTimeout(ok, ms));\n"
         "async function f() { await espera(20); return 5; }\n"
         "f().then((v) => console.log('valor', v));\n");
  EXPECT("js async", r.r.status == SCRIPT_OK && r.out == "valor 5\n", r);

  r = js("let n = 0;\nconst id = setInterval(() => { if (++n === 3) { clearInterval(id); console.log('fim', n); } }, 5);\n");
  EXPECT("js interval", r.r.status == SCRIPT_OK && r.out == "fim 3\n", r);

  r = js("Promise.reject(new Error('x'));\n");
  EXPECT("js unhandled", r.r.status == SCRIPT_ERROR, r);
  r = js("const p = Promise.reject(new Error('x'));\np.catch(() => console.log('tratada'));\n");
  EXPECT("js handled", r.r.status == SCRIPT_OK && r.out == "tratada\n", r);
  r = js("setTimeout(() => { throw new RangeError('no timer'); }, 1);\n");
  EXPECT("js timer throw", r.r.status == SCRIPT_ERROR && has(r.r.error, "RangeError"), r);

  r = js("console.log(typeof require, typeof fetch, typeof Atomics, JSON.stringify(tembed.permissions()));\n");
  EXPECT("js globals", r.r.status == SCRIPT_OK && has(r.out, "undefined undefined") && has(r.out, "\"read\":true"), r);
}

static void testJsFiles() {
  const std::string dir = std::string(kJsFolder) + "/app";
  fsys::create_directories(g_card + dir);
  writeCard(dir + "/dados.txt", "abc");
  writeCard(std::string(kJsFolder) + "/segredo.txt", "fora");

  Options o;
  o.folder = dir.c_str();
  Result r = js("console.log(fs.readFile('dados.txt'), fs.readFile('dados.txt', 'bytes').length);\n"
                "console.log(JSON.stringify(fs.stat('dados.txt')), fs.stat('nada'), fs.list());\n"
                "try { fs.writeFile('x.txt', '1'); } catch (e) { console.log('negado'); }\n"
                "try { fs.readFile('../segredo.txt'); } catch (e) { console.log('fora negado'); }\n",
                o);
  EXPECT("js read", r.r.status == SCRIPT_OK &&
                        r.out == "abc 3\n{\"isDir\":false,\"size\":3} null [\"dados.txt\"]\nnegado\nfora negado\n",
         r);
  CHECK(!fsys::exists(g_card + dir + "/x.txt"));

  o.perms = SCRIPT_PERM_READ | SCRIPT_PERM_WRITE;
  r = js("fs.writeFile('s.txt', 'a\\n'); fs.appendFile('s.txt', 'b\\n');\n"
         "fs.mkdir('sub'); fs.writeFileSync('sub/n.json', JSON.stringify({n: 2}));\n"
         "console.log(fs.readFileSync('s.txt', 'utf8').split('\\n').length, JSON.parse(fs.readFile('sub/n.json')).n);\n"
         "fs.remove('sub/n.json'); console.log(fs.existsSync('sub/n.json'), fs.statSync('sub').isDirectory());\n",
         o);
  EXPECT("js write", r.r.status == SCRIPT_OK && r.out == "3 2\nfalse true\n", r);
  CHECK(readHost(dir + "/s.txt") == "a\nb\n");

  r = js("fs.writeFile('../fora.txt', 'x');\n", o);
  EXPECT("js write escape", r.r.status == SCRIPT_ERROR, r);
  CHECK(!fsys::exists(g_card + kJsFolder + "/fora.txt"));

  o.perms = 0;
  r = js("fs.readFile('dados.txt');\n", o);
  EXPECT("js no perm", r.r.status == SCRIPT_ERROR, r);
}

static void testJsLeds() {
  Result r = js("tembed.led(0, 255, 0, 0);\n");
  EXPECT("js leds denied", r.r.status == SCRIPT_ERROR && r.ledCalls == 0, r);
  Options o;
  o.perms = SCRIPT_PERM_LEDS;
  r = js("console.log(tembed.ledCount()); tembed.leds(9, 8, 7); tembed.led(3, 1, 2, 3); tembed.ledsOff();\n", o);
  EXPECT("js leds", r.r.status == SCRIPT_OK && r.out == "8\n" && r.ledCalls == 3, r);
  CHECK((r.leds[3] == std::array<int, 3>{0, 0, 0}));
}

int main() {
  char templ[] = "/tmp/tembed-card-XXXXXX";
  const char* made = mkdtemp(templ);
  assert(made != nullptr);
  g_card = made;
  fsys::create_directories(g_card + kPyFolder);
  fsys::create_directories(g_card + kJsFolder);
  fsys::create_directories(g_card + "/T-EMBED-AI/CONFIG");
  std::ofstream(g_card + "/T-EMBED-AI/CONFIG/ai.json") << "{\"segredo\": 1}";

  std::printf("%s · %s\n", script_python_version(), script_js_version());
  testPython();
  testPythonFiles();
  testPythonLeds();
  testJs();
  testJsFiles();
  testJsLeds();

  // The runs left the settings alone.
  CHECK(readHost("/T-EMBED-AI/CONFIG/ai.json") == "{\"segredo\": 1}");
  fsys::remove_all(g_card);
  if (g_failures > 0) {
    std::fprintf(stderr, "scripts: %d falha(s)\n", g_failures);
    return 1;
  }
  std::puts("scripts (MicroPython e QuickJS): ok");
  return 0;
}
