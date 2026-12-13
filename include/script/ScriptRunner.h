#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "core/Psram.h"
#include "script/ScriptApi.h"
#include "script/ScriptSandbox.h"

class FileOps;
class Rgb;

// Runs one Python or JavaScript script at a time in its own FreeRTOS task
// ("script", core 0, priority 1) and is the board side of script_host_t:
// console output, input() through the on-screen keyboard, the stop button,
// the time limit, PSRAM for the interpreter, files through ScriptSandbox and
// FileOps (SPI lock), and the LED ring.
//
// The UI task calls start(), polls takeOutput() / takeInputRequest() /
// state() from tick(), answers input with answer(), and calls finish() once
// it has shown the result.  Nothing runs unless start() is called, and the
// apps call it only from the confirmation screen.
class ScriptRunner {
 public:
  enum class Lang : uint8_t { kPython, kJavaScript };
  enum class State : uint8_t { kIdle, kRunning, kFinished };

  struct Prefs {
    ScriptSandbox::Files files{ScriptSandbox::Files::kRead};
    bool leds{false};
    uint8_t timeout{2};  // index into kTimeoutSeconds
    uint8_t heap{2};     // index into kHeapKb
  };
  static constexpr uint8_t kTimeoutCount = 6;
  static constexpr uint32_t kTimeoutSeconds[kTimeoutCount] = {10, 30, 60, 300, 1800, 0};  // 0 = none
  static constexpr uint8_t kHeapCount = 4;
  static constexpr uint16_t kHeapKb[kHeapCount] = {256, 512, 1024, 2048};
  static constexpr size_t kStackBytes = 32 * 1024;
  static constexpr size_t kStackMargin = 6 * 1024;  // for the host calls (SD, printf)

  struct Job {
    Lang lang{Lang::kPython};
    PString source;
    PString name;    // shown in errors and titles ("main.py")
    PString folder;  // folder of the script ("" for code not saved yet)
    PString path;    // its file, when it came from one
    bool fromAi{false};
    bool fromEditor{false};  // started from the editor, which is under the run screen
  };
  struct Chunk {
    uint8_t stream{SCRIPT_OUT};
    PString text;
  };

  void begin(FileOps& files, Rgb& rgb);
  Prefs& prefs() { return prefs_; }
  void savePrefs();

  // False with a reason when it cannot start (already running, PSRAM or
  // internal RAM short).  `job` is moved in.
  bool start(Job&& job, char* why, size_t whySize);
  void stop();
  State state() const { return state_; }
  bool running() const { return state_ == State::kRunning; }
  const Job& job() const { return job_; }
  // True once per input() / prompt() call, with its prompt.
  bool takeInputRequest(PString& prompt);
  bool waitingInput() const { return input_ == Input::kAsking; }
  void answer(bool accepted, const char* text);
  // Appends what the script printed since the last call.
  bool takeOutput(PVector<Chunk>& out);
  // Valid in kFinished.
  const script_result_t& result() const { return result_; }
  uint32_t elapsedMs() const;
  uint32_t heapLimit() const { return static_cast<uint32_t>(kHeapKb[prefs_.heap]) * 1024; }
  // kFinished -> kIdle.
  void finish();

  static const char* langName(Lang lang);
  static const char* engineName(Lang lang);
  // What the AI must know to write code that runs here (Portuguese).
  static const char* aiRuntimeNote(Lang lang);
  static const char* defaultFolder(Lang lang);
  static const char* extension(Lang lang);
  // .py -> Python, .js / .mjs -> JavaScript.
  static bool langForPath(const char* path, Lang& out);
  static bool langForTag(const char* tag, Lang& out);  // code block language
  static void timeoutLabel(uint8_t index, char* out, size_t size);
  static const char* filesLabel(ScriptSandbox::Files files);

 private:
  enum class Input : uint8_t { kNone, kAsking, kAnswered, kCancelled };

  static void taskEntry(void* arg);
  void runTask();
  bool timeUp() const;

  // script_host_t callbacks (ctx = this).
  static void* hostAlloc(void* ctx, size_t size);
  static void* hostRealloc(void* ctx, void* ptr, size_t size);
  static void hostFree(void* ctx, void* ptr);
  static void hostWrite(void* ctx, int stream, const char* data, size_t len);
  static int hostReadLine(void* ctx, const char* prompt, char* out, size_t cap);
  static int hostPoll(void* ctx);
  static void hostSleep(void* ctx, uint32_t ms);
  static uint32_t hostTicks(void* ctx);
  static uint32_t hostRandom(void* ctx);
  static int hostPermissions(void* ctx);
  static int hostStat(void* ctx, const char* path, int* isDir, uint32_t* size);
  static int hostRead(void* ctx, const char* path, char* buf, size_t cap, size_t* len);
  static int hostWriteFile(void* ctx, const char* path, const char* data, size_t len, int append);
  static int hostRemove(void* ctx, const char* path);
  static int hostMkdir(void* ctx, const char* path);
  static int hostList(void* ctx, const char* path, script_list_fn emit, void* user);
  static int hostImportStat(void* ctx, const char* path, int* isDir);
  static int hostImportRead(void* ctx, const char* path, char* buf, size_t cap, size_t* len);
  static int hostLedCount(void* ctx);
  static int hostLedSet(void* ctx, int index, uint8_t r, uint8_t g, uint8_t b);

  int statPath(const PString& full, int* isDir, uint32_t* size);
  int readPath(const PString& full, char* buf, size_t cap, size_t* len);

  FileOps* files_{nullptr};
  Rgb* rgb_{nullptr};
  Prefs prefs_;
  script_host_t host_{};
  ScriptSandbox sandbox_;
  Job job_;
  script_result_t result_{};
  TaskHandle_t task_{nullptr};
  SemaphoreHandle_t mutex_{nullptr};
  SemaphoreHandle_t inputReady_{nullptr};
  volatile State state_{State::kIdle};
  volatile bool stop_{false};
  volatile Input input_{Input::kNone};
  bool inputShown_{false};
  PString prompt_;
  PString answer_;
  PVector<Chunk> pending_;
  volatile size_t pendingBytes_{0};
  bool ledsAllowed_{false};
  bool ledsUsed_{false};
  uint32_t timeoutMs_{0};
  uint32_t startedAt_{0};
  uint32_t finishedAt_{0};
  volatile uint32_t inputWaitMs_{0};
  uint32_t lastYield_{0};
};
