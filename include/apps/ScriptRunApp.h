#pragma once

#include "core/App.h"
#include "core/Psram.h"
#include "script/ScriptRunner.h"
#include "ui/Keyboard.h"
#include "ui/ListView.h"
#include "ui/Sheet.h"

// Runs one script: confirmation screen (what it is, what it may use), then
// a console with its output, input() through the keyboard, the stop button
// and the result (time, memory, error line).  Nothing runs before the user
// chooses "Executar agora".
//
//   confirm: rotate choose · press select · button back
//   running: rotate scroll · press stop · button stop
//   finished: rotate scroll · press options · button close
class ScriptRunApp : public App {
 public:
  void begin(ScriptRunner& runner) { runner_ = &runner; }
  // Configure before pushing.
  void open(ScriptRunner::Job&& job);

  const char* name() const override { return "Executar script"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kPlay; }
  void onEnter() override;
  void onExit() override;
  void onResume() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;
  bool keepAwake() const override { return phase_ == Phase::kRunning; }

 private:
  enum class Phase : uint8_t { kConfirm, kRunning, kFinished };
  enum ConfirmRow : uint8_t { kRun, kFiles, kLeds, kTimeout, kMemory, kEdit, kCancel };
  enum Action : int { kRerun = 1, kOpenEditor, kAskAi, kSaveScript, kSaveOutput, kCopyOutput, kClose };
  struct Line {
    uint8_t stream{SCRIPT_OUT};
    bool closed{false};
    PString text;
  };
  struct Row {
    uint32_t line;
    uint32_t start;
    uint32_t end;
  };

  void start();
  bool canOpenEditor() const;
  void rebuildConfirm();
  ListRow confirmRow(uint16_t index, char* scratch, size_t size);
  void choose(ConfirmRow row);
  void openActions();
  void runAction(int action);
  void askInput(const PString& prompt);
  void saveOutput();
  void saveScript();
  void askAiToFix();
  PString outputText(bool errorsOnly, size_t maxBytes) const;

  void append(uint8_t stream, const PString& text);
  void wrapFrom(size_t line);
  void trim();
  int16_t consoleRows(Gfx& gfx) const;

  void drawConfirm(Gfx& gfx);
  void drawConsole(Gfx& gfx);

  ScriptRunner* runner_{nullptr};
  ScriptRunner::Job job_;
  Phase phase_{Phase::kConfirm};
  ConfirmRow rows_[7]{};
  uint8_t rowCount_{0};
  ListView list_;
  Sheet sheet_;
  Keyboard keyboard_;
  PString prompt_;
  bool prefsChanged_{false};
  uint32_t sourceLines_{0};

  PVector<Line> lines_;
  PVector<Row> wrapped_;
  size_t bytes_{0};
  size_t dirtyFrom_{0};
  bool dirty_{false};
  int16_t cols_{0};
  size_t top_{0};
  bool follow_{true};
  script_result_t result_{};
  uint32_t elapsed_{0};
  uint32_t lastDraw_{0};
  mutable char title_[56]{};
};
