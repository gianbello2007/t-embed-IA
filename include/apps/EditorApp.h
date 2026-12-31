#pragma once

#include <FS.h>

#include "ai/Conversation.h"
#include "core/App.h"
#include "ui/Mascot.h"
#include "core/Psram.h"
#include "editor/LineDiff.h"
#include "editor/Syntax.h"
#include "editor/TextBuffer.h"
#include "ui/FilePicker.h"
#include "ui/Keyboard.h"
#include "ui/ListView.h"
#include "ui/Sheet.h"

class AiService;
class SpiBus;

// MicroSD file behind a TextBuffer (reads take the SPI lock).
class SdTextSource : public TextSource {
 public:
  void setBus(SpiBus* bus) { bus_ = bus; }
  bool open(const char* path);
  void close();
  bool isOpen() const { return open_; }
  uint32_t size() const override { return size_; }
  size_t read(uint32_t offset, char* out, size_t length) override;

 private:
  SpiBus* bus_{nullptr};
  fs::File file_;
  bool open_{false};
  uint32_t size_{0};
};

// Text and code editor for the MicroSD.
//
// Start page: new document / script, open, recent files.
// Editing:    rotate move between lines · press edit the line (keyboard,
//             new lines split it) · hold menu · button close (asks to save).
// The AI can propose a change to the whole file; it is shown as a diff and
// only applied after confirmation, never saved automatically.
class EditorApp : public App {
 public:
  void begin(AiService& ai);
  // Configure before pushing.  openFile() opens straight into the file,
  // optionally at `line` (1-based) and with a request for the AI, which is
  // sent once the file is loaded (its answer is reviewed as a diff).
  void openFile(const char* path, uint32_t line = 0, const char* aiRequest = nullptr);
  void openStart();
  // The file being edited ("": none), which nobody else may change.
  const char* openPath() const { return path_.c_str(); }
  // Back from a script started with Executar: jump to `line` (0 = stay)
  // and, with a request, ask the AI.  Call it before popping the run screen.
  void returnFromScript(uint32_t line, const char* aiRequest);

  const char* name() const override { return "Editor"; }
  const char* summary() const override { return "Escreva textos e códigos"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kEditor; }
  void onEnter() override;
  void onExit() override;
  void onResume() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  enum class Mode : uint8_t { kStart, kLoading, kEdit, kAiWaiting, kReview };
  enum Action : int {
    kLineMenu = 1,
    kInsertBelow,
    kInsertAbove,
    kDuplicate,
    kDeleteLine,
    kCopyLine,
    kCutLine,
    kPaste,
    kUndo,
    kGoto,
    kFind,
    kFindNext,
    kReplace,
    kReplaceLine,
    kReplaceAll,
    kSave,
    kSaveAs,
    kAskAi,
    kAnalyze,
    kTypeUsb,
    kRun,
    kInfo,
    kClose,
    kSaveAndClose,
    kDiscardAndClose,
    kApply,
    kApplyAsNew,
    kAiNotes,
    kAskAgain,
    kDiscardProposal,
    kNone,
  };
  struct ReviewRow {
    enum Kind : uint8_t { kHunk, kContext, kDeleted, kInserted } kind;
    uint32_t line;   // 0-based line number for display (old for -, new for +)
    uint32_t index;  // into current_ (context, deleted) or proposed_ (inserted)
  };

  // Start page.
  void showStart();
  void loadRecents();
  void rememberRecent(const char* path);
  void startNew(const char* suggested, const char* folder, const char* content);
  void chooseFile();
  bool handleStart(const InputEvent& event);
  void drawStart(Gfx& gfx);

  // Loading and saving.
  void beginLoad(const char* path);
  bool saveTo(const PString& target);
  void saveAs();
  void requestClose();
  void closeEditor();

  // Editing.
  bool handleEdit(const InputEvent& event);
  void runAction(int action);
  void openMainMenu();
  void openLineMenu();
  Keyboard::Kind lineKind() const;
  void editLine(size_t index);
  void insertLine(size_t index);
  void moveCursor(int32_t delta);
  void ensureVisible();
  void askFind(bool replace);
  void findNext(bool fromStart);
  void showInfo();
  void drawEdit(Gfx& gfx);
  int16_t drawLine(Gfx& gfx, size_t index, int16_t y, int16_t maxRows, bool cursor);

  // AI.
  void askAi();
  void startAi(const PString& instruction);
  void finishAi();
  void buildReview();
  void applyProposal();
  void saveProposalAs();
  bool handleReview(const InputEvent& event);
  void drawReview(Gfx& gfx);
  void analyzeInChat();
  void typeOnComputer();
  void runScript();
  void jumpAndAsk(uint32_t line, const PString& request);

  void toast(const char* text, uint16_t color = theme::kText);

  AiService* ai_{nullptr};
  Mode mode_{Mode::kStart};
  bool openedWithFile_{false};
  PString pendingPath_;
  uint32_t pendingLine_{0};
  PString pendingAi_;
  uint32_t loadLine_{0};  // applied once the file finishes loading
  PString loadAi_;
  PString path_;
  SdTextSource source_;
  TextBuffer buffer_;
  syntax::Lang lang_{syntax::Lang::kPlain};

  size_t cursor_{0};
  size_t top_{0};
  uint32_t lastRotate_{0};
  PString query_;
  PString replacement_;
  size_t matchLine_{SIZE_MAX};
  size_t matchColumn_{0};

  // Start page.
  PVector<PString> recents_;
  ListView startList_;

  // AI request and review.
  Conversation aiChat_;
  PString aiText_;
  PString aiInstruction_;
  PString aiNotes_;
  PVector<PString> current_;
  PVector<PString> proposed_;
  PVector<diff::Run> runs_;
  PVector<ReviewRow> review_;
  diff::Stats stats_{};
  bool truncated_{false};
  size_t reviewTop_{0};

  Sheet sheet_;
  bool closeAfterSave_{false};
  Keyboard keyboard_;
  FilePicker picker_;
  mutable char title_[48]{};
  PVector<syntax::Span> spans_;
  PString scratch_;
  Mascot mascot_;
};
