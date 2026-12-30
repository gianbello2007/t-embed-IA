#pragma once

#include "apps/ScriptRunApp.h"
#include "core/App.h"
#include "script/ScriptRunner.h"
#include "ui/FilePicker.h"
#include "ui/Keyboard.h"
#include "ui/ListView.h"
#include "ui/Sheet.h"

// Scripts: Python (MicroPython) and JavaScript (QuickJS) on the board.
//
// Runs .py / .js files from the MicroSD, creates new scripts, installs the
// examples and holds the default permissions and limits.  Other apps reach
// the run screen through runFile() and runJob(); every run goes through the
// confirmation screen first, never straight to execution.
class ScriptsApp : public App {
 public:
  static constexpr size_t kMaxSourceBytes = 256 * 1024;

  void begin(ScriptRunner& runner);

  // Opens the confirmation screen for a script file.  False with a toast
  // when it cannot be run (not .py/.js, too big, binary, unreadable).
  bool runFile(const char* path);
  // Same for code that came from somewhere else (the editor, an AI answer).
  void runJob(ScriptRunner::Job&& job);

  const char* name() const override { return "Scripts"; }
  const char* summary() const override { return "Rode Python e JavaScript aqui"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kPlay; }
  void onEnter() override;
  void onResume() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  enum class Page : uint8_t { kMain, kAbout };
  enum Row : uint8_t {
    kRunFile,
    kNewPython,
    kNewJs,
    kExamples,
    kFolder,
    kFiles,
    kLeds,
    kTimeout,
    kMemory,
    kAbout,
  };
  static constexpr uint8_t kRowCount = 10;

  ListRow row(uint16_t index, char* scratch, size_t size);
  void activate(Row row);
  void chooseFile();
  void newScript(ScriptRunner::Lang lang);
  void installExamples();
  void drawHeader(Gfx& gfx);
  void drawAbout(Gfx& gfx);

  ScriptRunner* runner_{nullptr};
  Page page_{Page::kMain};
  ListView list_;
  Keyboard keyboard_;
  FilePicker picker_;
  ScriptRunApp runApp_;
  bool prefsChanged_{false};
  int16_t aboutTop_{0};
};
