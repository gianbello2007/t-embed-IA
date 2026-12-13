#include "script/ScriptRunner.h"

#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

#include "hardware/Rgb.h"
#include "services/FileOps.h"

namespace {
constexpr const char* kNamespace = "tembed-script";
constexpr size_t kMaxPending = 32 * 1024;  // output waiting for the screen
constexpr size_t kPsramReserve = 256 * 1024;

class Lock {
 public:
  explicit Lock(SemaphoreHandle_t mutex) : mutex_(mutex) { xSemaphoreTake(mutex_, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mutex_); }

 private:
  SemaphoreHandle_t mutex_;
};

ScriptRunner* self(void* ctx) { return static_cast<ScriptRunner*>(ctx); }
}  // namespace

constexpr uint32_t ScriptRunner::kTimeoutSeconds[];
constexpr uint16_t ScriptRunner::kHeapKb[];

// ------------------------------------------------------------------ names

const char* ScriptRunner::langName(Lang lang) { return lang == Lang::kPython ? "Python" : "JavaScript"; }

const char* ScriptRunner::engineName(Lang lang) {
  return lang == Lang::kPython ? script_python_version() : script_js_version();
}

const char* ScriptRunner::aiRuntimeNote(Lang lang) {
  if (lang == Lang::kPython) {
    return "O script roda no próprio T-Embed AI em MicroPython 1.29 (não é CPython): sem pip, rede, "
           "threads nem módulos externos. Há print, input, open (arquivos só na pasta do script), os, "
           "os.path, json, re, math, cmath, random, time (sleep, sleep_ms, ticks_ms, ticks_diff, "
           "localtime), struct, array, collections, heapq, binascii, io, sys e tembed (led(i, r, g, b), "
           "leds(r, g, b), leds_off(), led_count(), permissions()).";
  }
  return "O script roda no próprio T-Embed AI em QuickJS-ng (JavaScript ES2023; não é Node.js nem "
         "navegador): sem npm, require, import, fetch, rede ou DOM. Há console.log, print, prompt, "
         "sleep(ms), setTimeout, setInterval, Promise, async/await, fs (readFile, writeFile, appendFile, "
         "list, stat, remove, mkdir; só na pasta do script) e tembed (led(i, r, g, b), leds(r, g, b), "
         "ledsOff(), ledCount(), permissions()).";
}

const char* ScriptRunner::defaultFolder(Lang lang) {
  return lang == Lang::kPython ? "/T-EMBED-AI/SCRIPTS/PYTHON" : "/T-EMBED-AI/SCRIPTS/JAVASCRIPT";
}

const char* ScriptRunner::extension(Lang lang) { return lang == Lang::kPython ? "py" : "js"; }

bool ScriptRunner::langForPath(const char* path, Lang& out) {
  const char* ext = paths::extension(path);
  if (strcasecmp(ext, "py") == 0) {
    out = Lang::kPython;
    return true;
  }
  if (strcasecmp(ext, "js") == 0 || strcasecmp(ext, "mjs") == 0) {
    out = Lang::kJavaScript;
    return true;
  }
  return false;
}

bool ScriptRunner::langForTag(const char* tag, Lang& out) {
  if (tag == nullptr) return false;
  if (strcasecmp(tag, "python") == 0 || strcasecmp(tag, "py") == 0 || strcasecmp(tag, "python3") == 0 ||
      strcasecmp(tag, "micropython") == 0) {
    out = Lang::kPython;
    return true;
  }
  if (strcasecmp(tag, "javascript") == 0 || strcasecmp(tag, "js") == 0 || strcasecmp(tag, "node") == 0 ||
      strcasecmp(tag, "mjs") == 0) {
    out = Lang::kJavaScript;
    return true;
  }
  return false;
}

void ScriptRunner::timeoutLabel(uint8_t index, char* out, size_t size) {
  const uint32_t s = kTimeoutSeconds[index < kTimeoutCount ? index : 2];
  if (s == 0) {
    snprintf(out, size, "sem limite");
  } else if (s < 60) {
    snprintf(out, size, "%u s", static_cast<unsigned>(s));
  } else {
    snprintf(out, size, "%u min", static_cast<unsigned>(s / 60));
  }
}

const char* ScriptRunner::filesLabel(ScriptSandbox::Files files) {
  switch (files) {
    case ScriptSandbox::Files::kNone:
      return "nenhum";
    case ScriptSandbox::Files::kRead:
      return "ler a pasta";
    case ScriptSandbox::Files::kReadWrite:
      return "ler e gravar na pasta";
  }
  return "";
}

// ------------------------------------------------------------------ setup

void ScriptRunner::begin(FileOps& files, Rgb& rgb) {
  files_ = &files;
  rgb_ = &rgb;
  mutex_ = xSemaphoreCreateMutex();
  inputReady_ = xSemaphoreCreateBinary();

  host_.ctx = this;
  host_.alloc = hostAlloc;
  host_.realloc = hostRealloc;
  host_.free = hostFree;
  host_.write = hostWrite;
  host_.read_line = hostReadLine;
  host_.poll = hostPoll;
  host_.sleep_ms = hostSleep;
  host_.ticks_ms = hostTicks;
  host_.random = hostRandom;
  host_.permissions = hostPermissions;
  host_.file_stat = hostStat;
  host_.file_read = hostRead;
  host_.file_write = hostWriteFile;
  host_.file_remove = hostRemove;
  host_.file_mkdir = hostMkdir;
  host_.file_list = hostList;
  host_.import_stat = hostImportStat;
  host_.import_read = hostImportRead;
  host_.led_count = hostLedCount;
  host_.led_set = hostLedSet;

  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return;
  const uint8_t files_level = prefs.getUChar("files", static_cast<uint8_t>(prefs_.files));
  prefs_.files = files_level <= 2 ? static_cast<ScriptSandbox::Files>(files_level) : ScriptSandbox::Files::kRead;
  prefs_.leds = prefs.getBool("leds", prefs_.leds);
  prefs_.timeout = prefs.getUChar("timeout", prefs_.timeout);
  if (prefs_.timeout >= kTimeoutCount) prefs_.timeout = 2;
  prefs_.heap = prefs.getUChar("heap", prefs_.heap);
  if (prefs_.heap >= kHeapCount) prefs_.heap = 2;
  prefs.end();
}

void ScriptRunner::savePrefs() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return;
  prefs.putUChar("files", static_cast<uint8_t>(prefs_.files));
  prefs.putBool("leds", prefs_.leds);
  prefs.putUChar("timeout", prefs_.timeout);
  prefs.putUChar("heap", prefs_.heap);
  prefs.end();
}

// ------------------------------------------------------------------ control (UI task)

bool ScriptRunner::start(Job&& job, char* why, size_t whySize) {
  if (state_ != State::kIdle) {
    snprintf(why, whySize, "Já há um script em execução");
    return false;
  }
  const size_t heap = heapLimit();
  if (heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) < heap + kPsramReserve) {
    snprintf(why, whySize, "PSRAM livre insuficiente para %u KB: escolha menos memória",
             static_cast<unsigned>(heap / 1024));
    return false;
  }
  if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < kStackBytes + 8 * 1024) {
    snprintf(why, whySize, "Memória interna insuficiente: feche o chat ou aguarde e tente de novo");
    return false;
  }

  job_ = std::move(job);
  if (job_.name.empty()) {
    job_.name = job_.lang == Lang::kPython ? "script.py" : "script.js";
  }
  sandbox_.configure(job_.folder.empty() ? nullptr : job_.folder.c_str(), defaultFolder(job_.lang),
                     prefs_.files);
  memset(&result_, 0, sizeof(result_));
  pending_.clear();
  pendingBytes_ = 0;
  stop_ = false;
  input_ = Input::kNone;
  inputShown_ = false;
  inputWaitMs_ = 0;
  xSemaphoreTake(inputReady_, 0);  // drop a stale answer
  ledsAllowed_ = prefs_.leds;
  ledsUsed_ = false;
  timeoutMs_ = kTimeoutSeconds[prefs_.timeout] * 1000;
  startedAt_ = millis();
  lastYield_ = startedAt_;
  finishedAt_ = 0;
  state_ = State::kRunning;

  if (xTaskCreatePinnedToCore(taskEntry, "script", kStackBytes, this, 1, &task_, 0) != pdPASS) {
    state_ = State::kIdle;
    snprintf(why, whySize, "Não foi possível iniciar a tarefa do script (memória interna)");
    return false;
  }
  return true;
}

void ScriptRunner::stop() {
  if (state_ != State::kRunning) return;
  stop_ = true;
  xSemaphoreGive(inputReady_);  // wakes a pending input()
}

bool ScriptRunner::takeInputRequest(PString& prompt) {
  Lock lock(mutex_);
  if (input_ != Input::kAsking || inputShown_) return false;
  inputShown_ = true;
  prompt = prompt_;
  return true;
}

void ScriptRunner::answer(bool accepted, const char* text) {
  {
    Lock lock(mutex_);
    if (input_ != Input::kAsking) return;
    answer_.assign(accepted && text != nullptr ? text : "");
    input_ = accepted ? Input::kAnswered : Input::kCancelled;
  }
  xSemaphoreGive(inputReady_);
}

bool ScriptRunner::takeOutput(PVector<Chunk>& out) {
  Lock lock(mutex_);
  if (pending_.empty()) return false;
  for (Chunk& chunk : pending_) out.push_back(std::move(chunk));
  pending_.clear();
  pendingBytes_ = 0;
  return true;
}

uint32_t ScriptRunner::elapsedMs() const {
  const uint32_t end = state_ == State::kFinished ? finishedAt_ : millis();
  const uint32_t total = end - startedAt_;
  return total > inputWaitMs_ ? total - inputWaitMs_ : 0;
}

void ScriptRunner::finish() {
  if (state_ != State::kFinished) return;
  job_.source.clear();
  job_.source.shrink_to_fit();
  state_ = State::kIdle;
}

// ------------------------------------------------------------------ script task

void ScriptRunner::taskEntry(void* arg) {
  self(arg)->runTask();
  vTaskDelete(nullptr);
}

void ScriptRunner::runTask() {
  script_run_t run{};
  run.source = job_.source.c_str();
  run.length = job_.source.size();
  run.name = job_.name.c_str();
  run.heap_bytes = heapLimit();
  run.stack_bytes = kStackBytes - kStackMargin;
  run.host = &host_;
  if (job_.lang == Lang::kPython) {
    script_python_run(&run, &result_);
  } else {
    script_js_run(&run, &result_);
  }
  if (ledsUsed_) rgb_->endScript();
  finishedAt_ = millis();
  task_ = nullptr;
  __sync_synchronize();
  state_ = State::kFinished;
}

bool ScriptRunner::timeUp() const {
  if (timeoutMs_ == 0) return false;
  return millis() - startedAt_ - inputWaitMs_ >= timeoutMs_;
}

// ------------------------------------------------------------------ host: memory, console, time

void* ScriptRunner::hostAlloc(void*, size_t size) {
  return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void* ScriptRunner::hostRealloc(void*, void* ptr, size_t size) {
  return heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void ScriptRunner::hostFree(void*, void* ptr) { heap_caps_free(ptr); }

void ScriptRunner::hostWrite(void* ctx, int stream, const char* data, size_t len) {
  ScriptRunner* r = self(ctx);
  // Let the screen catch up instead of buffering without limit.
  while (r->pendingBytes_ > kMaxPending && !r->stop_) vTaskDelay(pdMS_TO_TICKS(10));
  Lock lock(r->mutex_);
  if (!r->pending_.empty() && r->pending_.back().stream == stream && r->pending_.back().text.size() < 2048) {
    r->pending_.back().text.append(data, len);
  } else {
    Chunk chunk;
    chunk.stream = static_cast<uint8_t>(stream);
    chunk.text.assign(data, len);
    r->pending_.push_back(std::move(chunk));
  }
  r->pendingBytes_ += len;
}

int ScriptRunner::hostReadLine(void* ctx, const char* prompt, char* out, size_t cap) {
  ScriptRunner* r = self(ctx);
  {
    Lock lock(r->mutex_);
    r->prompt_.assign(prompt != nullptr ? prompt : "");
    r->answer_.clear();
    r->inputShown_ = false;
    r->input_ = Input::kAsking;
  }
  const uint32_t began = millis();
  while (!r->stop_) {
    if (xSemaphoreTake(r->inputReady_, pdMS_TO_TICKS(50)) == pdTRUE) break;
  }
  int result = -1;
  {
    Lock lock(r->mutex_);
    if (r->input_ == Input::kAnswered && !r->stop_) {
      size_t n = r->answer_.size();
      if (n >= cap) {
        n = cap - 1;
        while (n > 0 && (static_cast<uint8_t>(r->answer_[n]) & 0xC0) == 0x80) --n;
      }
      memcpy(out, r->answer_.data(), n);
      out[n] = '\0';
      result = static_cast<int>(n);
    }
    r->input_ = Input::kNone;
  }
  r->inputWaitMs_ += millis() - began;
  r->lastYield_ = millis();
  return result;
}

int ScriptRunner::hostPoll(void* ctx) {
  ScriptRunner* r = self(ctx);
  if (r->stop_) return SCRIPT_STOP;
  if (r->timeUp()) return SCRIPT_TIME_UP;
  const uint32_t now = millis();
  if (now - r->lastYield_ >= 30) {
    r->lastYield_ = now;
    vTaskDelay(1);  // lets IDLE0 feed the watchdog and Wi-Fi run
  }
  return SCRIPT_RUN;
}

void ScriptRunner::hostSleep(void* ctx, uint32_t ms) {
  ScriptRunner* r = self(ctx);
  const uint32_t end = millis() + ms;
  while (!r->stop_ && !r->timeUp()) {
    const int32_t remain = static_cast<int32_t>(end - millis());
    if (remain <= 0) break;
    const TickType_t ticks = pdMS_TO_TICKS(remain < 20 ? remain : 20);
    vTaskDelay(ticks > 0 ? ticks : 1);
  }
  r->lastYield_ = millis();
}

uint32_t ScriptRunner::hostTicks(void*) { return millis(); }

uint32_t ScriptRunner::hostRandom(void*) { return esp_random(); }

int ScriptRunner::hostPermissions(void* ctx) {
  ScriptRunner* r = self(ctx);
  int bits = 0;
  if (r->sandbox_.files() != ScriptSandbox::Files::kNone) bits |= SCRIPT_PERM_READ;
  if (r->sandbox_.files() == ScriptSandbox::Files::kReadWrite) bits |= SCRIPT_PERM_WRITE;
  if (r->ledsAllowed_) bits |= SCRIPT_PERM_LEDS;
  return bits;
}

// ------------------------------------------------------------------ host: files

int ScriptRunner::statPath(const PString& full, int* isDir, uint32_t* size) {
  if (!files_->available()) return SCRIPT_FS_IO;
  DirEntry entry;
  if (!files_->stat(full.c_str(), entry)) return SCRIPT_FS_NOT_FOUND;
  *isDir = entry.directory ? 1 : 0;
  *size = entry.size;
  return SCRIPT_FS_OK;
}

int ScriptRunner::readPath(const PString& full, char* buf, size_t cap, size_t* len) {
  int isDir = 0;
  uint32_t size = 0;
  const int rc = statPath(full, &isDir, &size);
  if (rc != SCRIPT_FS_OK) return rc;
  if (isDir) return SCRIPT_FS_IS_DIR;
  if (size > cap) return SCRIPT_FS_TOO_BIG;
  PString data;
  if (!files_->readText(full.c_str(), data, cap)) return SCRIPT_FS_IO;
  memcpy(buf, data.data(), data.size());
  *len = data.size();
  return SCRIPT_FS_OK;
}

int ScriptRunner::hostStat(void* ctx, const char* path, int* isDir, uint32_t* size) {
  ScriptRunner* r = self(ctx);
  PString full;
  const int rc = r->sandbox_.resolve(path, false, full);
  return rc != SCRIPT_FS_OK ? rc : r->statPath(full, isDir, size);
}

int ScriptRunner::hostRead(void* ctx, const char* path, char* buf, size_t cap, size_t* len) {
  ScriptRunner* r = self(ctx);
  PString full;
  const int rc = r->sandbox_.resolve(path, false, full);
  return rc != SCRIPT_FS_OK ? rc : r->readPath(full, buf, cap, len);
}

int ScriptRunner::hostWriteFile(void* ctx, const char* path, const char* data, size_t len, int append) {
  ScriptRunner* r = self(ctx);
  PString full;
  const int rc = r->sandbox_.resolve(path, true, full);
  if (rc != SCRIPT_FS_OK) return rc;
  if (!r->files_->available()) return SCRIPT_FS_IO;
  int isDir = 0;
  uint32_t size = 0;
  if (r->statPath(full, &isDir, &size) == SCRIPT_FS_OK && isDir) return SCRIPT_FS_IS_DIR;
  const bool ok = append ? r->files_->appendText(full.c_str(), data, len)
                         : r->files_->writeText(full.c_str(), data, len);
  return ok ? SCRIPT_FS_OK : SCRIPT_FS_IO;
}

int ScriptRunner::hostRemove(void* ctx, const char* path) {
  ScriptRunner* r = self(ctx);
  PString full;
  int rc = r->sandbox_.resolve(path, true, full);
  if (rc != SCRIPT_FS_OK) return rc;
  int isDir = 0;
  uint32_t size = 0;
  rc = r->statPath(full, &isDir, &size);
  if (rc != SCRIPT_FS_OK) return rc;
  if (isDir) return SCRIPT_FS_IS_DIR;
  return r->files_->removeFile(full.c_str()) ? SCRIPT_FS_OK : SCRIPT_FS_IO;
}

int ScriptRunner::hostMkdir(void* ctx, const char* path) {
  ScriptRunner* r = self(ctx);
  PString full;
  const int rc = r->sandbox_.resolve(path, true, full);
  if (rc != SCRIPT_FS_OK) return rc;
  if (!r->files_->available()) return SCRIPT_FS_IO;
  if (r->files_->exists(full.c_str())) return SCRIPT_FS_OK;
  return r->files_->makeDirectory(full.c_str()) ? SCRIPT_FS_OK : SCRIPT_FS_IO;
}

int ScriptRunner::hostList(void* ctx, const char* path, script_list_fn emit, void* user) {
  ScriptRunner* r = self(ctx);
  PString full;
  int rc = r->sandbox_.resolve(path, false, full);
  if (rc != SCRIPT_FS_OK) return rc;
  int isDir = 0;
  uint32_t size = 0;
  rc = r->statPath(full, &isDir, &size);
  if (rc != SCRIPT_FS_OK) return rc;
  if (!isDir) return SCRIPT_FS_INVALID;
  PVector<DirEntry> entries;
  if (!r->files_->list(full.c_str(), entries, SortMode::kName, 1000)) return SCRIPT_FS_IO;
  for (const DirEntry& entry : entries) emit(user, entry.name.c_str(), entry.directory ? 1 : 0, entry.size);
  return SCRIPT_FS_OK;
}

int ScriptRunner::hostImportStat(void* ctx, const char* path, int* isDir) {
  ScriptRunner* r = self(ctx);
  PString full;
  const int rc = r->sandbox_.resolveImport(path, full);
  uint32_t size = 0;
  return rc != SCRIPT_FS_OK ? rc : r->statPath(full, isDir, &size);
}

int ScriptRunner::hostImportRead(void* ctx, const char* path, char* buf, size_t cap, size_t* len) {
  ScriptRunner* r = self(ctx);
  PString full;
  const int rc = r->sandbox_.resolveImport(path, full);
  return rc != SCRIPT_FS_OK ? rc : r->readPath(full, buf, cap, len);
}

// ------------------------------------------------------------------ host: LEDs

int ScriptRunner::hostLedCount(void* ctx) { return self(ctx)->rgb_->count(); }

int ScriptRunner::hostLedSet(void* ctx, int index, uint8_t red, uint8_t green, uint8_t blue) {
  ScriptRunner* r = self(ctx);
  if (!r->ledsAllowed_) return SCRIPT_FS_DENIED;
  if (index >= r->rgb_->count()) return SCRIPT_FS_INVALID;
  if (!r->ledsUsed_) {
    r->ledsUsed_ = true;
    r->rgb_->beginScript();
  }
  r->rgb_->setScriptPixel(index, red, green, blue);
  return SCRIPT_FS_OK;
}
