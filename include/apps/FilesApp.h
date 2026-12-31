#pragma once

#include "core/App.h"
#include "ui/Mascot.h"
#include "core/Psram.h"
#include "services/FileOps.h"
#include "ui/Keyboard.h"
#include "ui/ListView.h"
#include "ui/Sheet.h"

// MicroSD file manager.
//
//   rotate move · press open folder / file actions · hold actions (file and
//   folder) · button up one folder, then close
//
// Copy, move, delete, folder size and search run in slices from tick(), with
// a progress card; destructive actions always ask first.  System folders
// (/T-EMBED-AI and its standard subfolders) cannot be renamed, moved or deleted.
class FilesApp : public App {
 public:
  void begin(FileOps& ops);
  // Before pushing: start in this folder (default /T-EMBED-AI).
  void openAt(const char* directory);
  // Someone else (the phone) changed the card.
  void refresh();

  const char* name() const override { return "Arquivos"; }
  const char* summary() const override { return "Seus arquivos no MicroSD"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kFolder; }
  void onEnter() override;
  void onResume() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  enum class Page : uint8_t { kBrowse, kResults };
  enum Action : int {
    kOpenFolder = 1,
    kOpenEditor,
    kAttach,
    kRename,
    kCopy,
    kCut,
    kDuplicate,
    kDelete,
    kConfirmDelete,
    kProperties,
    kPaste,
    kNewFolder,
    kNewFile,
    kSearch,
    kGoto,
    kSort,
    kSpace,
    kRemount,
    kTypeUsb,
    kSendUsb,
    kRunScript,
    kLocation = 100,  // + index into the locations table
    kNone = 999,
  };

  void load(const char* directory, const char* select = nullptr);
  void reload();
  void goUp();
  const DirEntry* selectedEntry() const;
  PString selectedPath() const;
  void openEntrySheet();
  void runAction(int action);
  void askName(const char* prompt, const char* initial, int action);
  void startJob(const char* title);
  void finishJob();
  void showProperties(const DirEntry& entry, const PString& path);
  void openEditor(const PString& path);
  void attachToChat(const PString& path, uint32_t size);

  bool handleBrowse(const InputEvent& event);
  bool handleResults(const InputEvent& event);
  void drawBrowse(Gfx& gfx);
  void drawResults(Gfx& gfx);

  FileOps* ops_{nullptr};
  Page page_{Page::kBrowse};
  PString start_{"/T-EMBED-AI"};
  PString directory_{"/T-EMBED-AI"};
  PVector<DirEntry> entries_;
  ListView list_;
  SortMode sort_{SortMode::kName};
  bool error_{false};
  uint64_t freeBytes_{0};

  struct ClipboardEntry {
    PString path;
    bool cut{false};
  } clip_;

  FileJob job_;
  bool jobPending_{false};
  char jobTitle_[40]{};
  PString jobSubject_;  // path the job acts on (properties, delete)

  PVector<PString> results_;
  ListView resultsList_;
  PString query_;

  Sheet sheet_;
  Keyboard keyboard_;
  mutable char title_[40]{};
  Mascot mascot_;
};
