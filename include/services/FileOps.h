#pragma once

#include <Arduino.h>
#include <FS.h>

#include "core/Psram.h"

class SpiBus;
class Storage;

// Path helpers (UTF-8, '/' separated, no trailing slash except the root).
namespace paths {
PString join(const char* directory, const char* name);
PString parent(const char* path);
const char* base(const char* path);
// Extension without the dot, or "" when there is none.
const char* extension(const char* path);
// A FAT-safe file or folder name: 1..96 bytes, no / \ : * ? " < > | and no
// control characters, not "." or "..", no trailing space or dot.
bool validName(const char* name);
// True when `path` is `ancestor` or lies inside it.
bool within(const char* path, const char* ancestor);
}  // namespace paths

struct DirEntry {
  PString name;
  uint32_t size{0};
  time_t modified{0};
  bool directory{false};
};

enum class SortMode : uint8_t { kName, kSize, kDate };

// MicroSD file operations for the apps.  Every public call takes the SPI
// lock itself (the card shares the bus with the display), so never call one
// while already holding the lock.
class FileOps {
 public:
  static constexpr const char* kJournal = "/T-EMBED-AI/CONFIG/commit.journal";
  static constexpr const char* kTempDirectory = "/T-EMBED-AI/TEMP";

  void begin(Storage& storage, SpiBus& bus);
  bool available() const;
  SpiBus& bus() { return *bus_; }

  // Folders first, then by the chosen order.  Hidden names (".x") are skipped.
  bool list(const char* directory, PVector<DirEntry>& out, SortMode sort = SortMode::kName,
            size_t maxEntries = 500);
  bool stat(const char* path, DirEntry& out);
  bool exists(const char* path);
  bool makeDirectory(const char* path);
  // Creates (or truncates) a file with `content`.
  bool createFile(const char* path, const char* content = "");
  bool rename(const char* from, const char* to);
  bool removeFile(const char* path);
  // "name.ext" if free in `directory`, else "name (2).ext", "name (3).ext"…
  PString uniqueName(const char* directory, const char* name);
  uint64_t freeBytes() const;
  uint64_t totalBytes() const;
  // The root and the T-EMBED-AI system folders cannot be renamed, moved or deleted.
  bool isProtected(const char* path) const;

  // Replaces `target` with the complete file `temp`.  A journal on the card
  // lets recover() finish the swap if power is lost half-way.
  bool commitReplace(const char* temp, const char* target);
  // At boot: finishes an interrupted commit, restores chat files left as
  // .tmp and empties the TEMP folder.
  void recover();

  // Small text files (config, recents).  writeText is atomic.
  bool readText(const char* path, PString& out, size_t maxBytes = 16384);
  // Up to `maxBytes` starting at `offset` (the tail of a log, for example).
  bool readRange(const char* path, uint32_t offset, size_t maxBytes, PString& out);
  bool writeText(const char* path, const char* data, size_t length);

 private:
  bool existsLocked(const char* path);
  void emptyDirectoryLocked(const char* path, uint8_t depth);

  Storage* storage_{nullptr};
  SpiBus* bus_{nullptr};
};

// Long file operations, run a slice at a time from an app's tick() so the
// interface keeps drawing.  One job at a time per instance.
class FileJob {
 public:
  enum class Kind : uint8_t { kNone, kCopy, kMove, kDelete, kMeasure, kSearch };
  enum class Phase : uint8_t { kIdle, kPlanning, kRunning, kDone, kFailed, kCancelled };
  static constexpr size_t kMaxItems = 5000;
  static constexpr size_t kMaxResults = 100;

  void begin(FileOps& ops);
  // Copy or move `source` (file or folder) into `targetDirectory`; a name
  // that already exists there gets a " (2)" suffix.
  bool startCopy(const char* source, const char* targetDirectory);
  bool startMove(const char* source, const char* targetDirectory);
  bool startDelete(const char* path);
  bool startMeasure(const char* path);
  bool startSearch(const char* root, const char* query);
  // Works for about `budgetMs` milliseconds.
  void step(uint32_t budgetMs);
  void cancel() { cancelRequested_ = true; }
  void reset();

  Kind kind() const { return kind_; }
  Phase phase() const { return phase_; }
  bool active() const { return phase_ == Phase::kPlanning || phase_ == Phase::kRunning; }
  float progress() const;
  uint32_t itemsDone() const { return itemsDone_; }
  uint32_t itemsTotal() const { return static_cast<uint32_t>(items_.size()); }
  uint32_t filesTotal() const { return filesTotal_; }
  uint32_t foldersTotal() const { return foldersTotal_; }
  uint64_t bytesTotal() const { return bytesTotal_; }
  const char* error() const { return error_; }
  const PString& source() const { return source_; }
  const PString& target() const { return target_; }
  const PVector<PString>& results() const { return results_; }

 private:
  struct Item {
    PString path;
    uint32_t size{0};
    bool directory{false};
  };

  bool startCommon(Kind kind, const char* source);
  void plan(uint32_t deadline);
  void run(uint32_t deadline);
  bool copyStep(const Item& item, uint32_t deadline);
  void fail(const char* why);
  void finishCancelled();
  PString mapped(const PString& path) const;

  FileOps* ops_{nullptr};
  Kind kind_{Kind::kNone};
  Phase phase_{Phase::kIdle};
  PString source_;
  PString target_;
  PString query_;
  PVector<Item> items_;
  PVector<PString> pending_;  // folders still to walk
  PVector<PString> results_;
  uint32_t itemsDone_{0};
  uint32_t filesTotal_{0};
  uint32_t foldersTotal_{0};
  uint64_t bytesTotal_{0};
  uint64_t bytesDone_{0};
  bool cancelRequested_{false};
  const char* error_{""};

  // Copy in progress.
  fs::File in_;
  fs::File out_;
  bool copying_{false};
  uint8_t* buffer_{nullptr};
};
