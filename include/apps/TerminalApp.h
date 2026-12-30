#pragma once

#include <stdarg.h>

#include "ai/CodeBlocks.h"
#include "ai/Conversation.h"
#include "apps/CodeActions.h"
#include "apps/CodeViewer.h"
#include "core/App.h"
#include "core/Psram.h"
#include "services/FileOps.h"
#include "ui/Keyboard.h"
#include "ui/RichText.h"
#include "ui/Sheet.h"

class AiConfig;
class AiService;
class ConversationStore;

// AI Terminal: the firmware's own command interpreter (not an operating
// system shell) with the AI agent built in.  Commands are grouped in modules
// (sistema, rede, arquivos, apps, ia, código) and only reach features that
// exist.  Code blocks from AI replies are numbered for the whole session and
// can be viewed, saved, opened in the editor, copied or changed.
//
//   rotate scroll · press type a command (or a question in AI mode)
//   hold menu · button cancel the running job / back
class TerminalApp : public App {
 public:
  void begin(AiConfig& config, AiService& ai, ConversationStore& store, FileOps& files);
  // Called every loop, also while another app is on screen.
  void service();

  const char* name() const override { return "Terminal"; }
  const char* summary() const override { return "Linha de comando com IA"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kTerminal; }
  void onEnter() override;
  void onResume() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  enum class Kind : uint8_t { kCommand, kAsk, kOutput, kError, kOk, kMuted, kBlock, kAi };
  struct Row {
    uint32_t start;
    uint16_t length;
  };
  struct Entry {
    Kind kind{Kind::kOutput};
    PString text;
    PVector<Row> rows;  // wrapped lines (monospaced kinds)
    RichText rich;      // kAi
    int16_t top{0};
    int16_t height{0};
  };

  using Handler = void (TerminalApp::*)(int argc, char* argv[], const char* line);
  struct Command {
    const char* name;
    const char* module;
    const char* usage;
    const char* help;
    Handler run;
  };
  static const Command kCommands[];
  static const size_t kCommandCount;

  enum class SheetMode : uint8_t { kMenu, kQuick, kRecent, kBlocks, kConfirm };
  enum MenuId : int {
    kMenuType = 1,
    kMenuAsk,
    kMenuBlocks,
    kMenuQuick,
    kMenuRecent,
    kMenuAiMode,
    kMenuFiles,
    kMenuNewSession,
    kMenuClear,
    kMenuHelp,
    kConfirmYes = 50,
    kConfirmNo,
    kQuickBase = 100,
    kRecentBase = 200,
    kBlockBase = 300,
  };
  enum class Pending : uint8_t { kNone, kRemoveFile, kRemoveTree };

  // Output.
  void print(Kind kind, const char* text);
  void printFormat(Kind kind, const char* format, ...) __attribute__((format(printf, 3, 4)));
  void layoutEntry(Entry& entry);
  void relayout();
  int16_t contentHeight() const;
  int16_t viewHeight() const;
  void scrollToEnd();
  void trimEntries();

  // Input and execution.
  void openPrompt(bool question);
  void submit(const String& text, bool question);
  void execute(const PString& line);
  const Command* find(const char* name) const;
  void remember(const PString& line);
  void loadHistory();
  void saveHistory();
  PString resolve(const char* arg) const;

  // Menu and sheets.
  void openMenu();
  void openQuick();
  void openRecent();
  void openBlocks();
  void handleSheet(int chosen);
  void confirm(Pending action, const PString& path, const char* question);

  // AI.
  bool ensureAiIdle();
  void askAi(const PString& prompt, const ChatAttachment* attachment = nullptr);
  void askAboutFile(const char* path, const char* task, const char* extra);
  void finishAi();
  void saveSession();
  bool blockArg(int argc, char* argv[], size_t& index);
  void viewBlock(size_t index);
  void askChange(size_t number);

  // File jobs.
  void startJob(const char* label);
  void finishJob();

  // Drawing.
  void drawEntry(Gfx& gfx, const Entry& entry, int16_t y, int16_t clipTop, int16_t clipBottom);
  void drawPrompt(Gfx& gfx);

  // Commands (TerminalCommands.cpp).
  void cmdHelp(int argc, char* argv[], const char* line);
  void cmdClear(int argc, char* argv[], const char* line);
  void cmdStatus(int argc, char* argv[], const char* line);
  void cmdBattery(int argc, char* argv[], const char* line);
  void cmdMem(int argc, char* argv[], const char* line);
  void cmdVersion(int argc, char* argv[], const char* line);
  void cmdUptime(int argc, char* argv[], const char* line);
  void cmdDate(int argc, char* argv[], const char* line);
  void cmdHistory(int argc, char* argv[], const char* line);
  void cmdWifi(int argc, char* argv[], const char* line);
  void cmdIp(int argc, char* argv[], const char* line);
  void cmdPwd(int argc, char* argv[], const char* line);
  void cmdCd(int argc, char* argv[], const char* line);
  void cmdLs(int argc, char* argv[], const char* line);
  void cmdTree(int argc, char* argv[], const char* line);
  void cmdCat(int argc, char* argv[], const char* line);
  void cmdMkdir(int argc, char* argv[], const char* line);
  void cmdTouch(int argc, char* argv[], const char* line);
  void cmdRm(int argc, char* argv[], const char* line);
  void cmdMv(int argc, char* argv[], const char* line);
  void cmdCp(int argc, char* argv[], const char* line);
  void cmdDu(int argc, char* argv[], const char* line);
  void cmdDf(int argc, char* argv[], const char* line);
  void cmdFind(int argc, char* argv[], const char* line);
  void cmdOpen(int argc, char* argv[], const char* line);
  void cmdChat(int argc, char* argv[], const char* line);
  void cmdFiles(int argc, char* argv[], const char* line);
  void cmdEditor(int argc, char* argv[], const char* line);
  void cmdScripts(int argc, char* argv[], const char* line);
  void cmdLab(int argc, char* argv[], const char* line);
  void cmdDiag(int argc, char* argv[], const char* line);
  void cmdRun(int argc, char* argv[], const char* line);
  void cmdSettings(int argc, char* argv[], const char* line);
  void cmdSystem(int argc, char* argv[], const char* line);
  void cmdAi(int argc, char* argv[], const char* line);
  void cmdFileTask(int argc, char* argv[], const char* line);
  void cmdLog(int argc, char* argv[], const char* line);
  void cmdOrganize(int argc, char* argv[], const char* line);
  void cmdNew(int argc, char* argv[], const char* line);
  void cmdProvider(int argc, char* argv[], const char* line);
  void cmdModel(int argc, char* argv[], const char* line);
  void cmdBlocks(int argc, char* argv[], const char* line);
  void cmdView(int argc, char* argv[], const char* line);
  void cmdSave(int argc, char* argv[], const char* line);
  void cmdEdit(int argc, char* argv[], const char* line);
  void cmdCopy(int argc, char* argv[], const char* line);
  void cmdChange(int argc, char* argv[], const char* line);
  void cmdUsb(int argc, char* argv[], const char* line);

  AiConfig* config_{nullptr};
  AiService* ai_{nullptr};
  ConversationStore* store_{nullptr};
  FileOps* files_{nullptr};

  PVector<Entry> entries_;
  PString cwd_{"/T-EMBED-AI"};
  PVector<PString> history_;
  bool historyLoaded_{false};
  bool aiMode_{false};
  bool welcomed_{false};

  float scroll_{0};
  float scrollTarget_{0};
  bool follow_{true};
  uint32_t lastStep_{0};
  uint32_t lastRotate_{0};

  // AI session (saved with the chats as "Terminal · …").
  Conversation session_;
  PVector<CodeBlock> blocks_;
  bool streaming_{false};
  PString streamText_;
  RichText streamView_;
  uint32_t lastStreamLayout_{0};

  // Asynchronous work.
  FileJob job_;
  char jobLabel_[48]{};
  bool scanWatch_{false};
  uint32_t scanRequestedAt_{0};

  Sheet sheet_;
  SheetMode sheetMode_{SheetMode::kMenu};
  Pending pending_{Pending::kNone};
  PString pendingPath_;

  Keyboard keyboard_;
  CodeActions actions_;
  CodeViewer viewer_;
  mutable char title_[48]{};
};
