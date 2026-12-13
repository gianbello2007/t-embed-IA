#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/Psram.h"

// Bytes of the file being edited (the MicroSD file on the board, a string in
// the host tests).
class TextSource {
 public:
  virtual ~TextSource() = default;
  virtual uint32_t size() const = 0;
  // Reads up to `length` bytes at `offset`; returns how many were read.
  virtual size_t read(uint32_t offset, char* out, size_t length) = 0;
};

class TextSink {
 public:
  virtual ~TextSink() = default;
  virtual bool write(const char* data, size_t length) = 0;
};

// Line-based document that never holds the whole file in memory: each line
// is either a slice of the original file (offset + length) or an edited copy
// in PSRAM.  Reads go through a small block cache.  Edits are grouped in
// undo steps; saving writes the document to a sink and then rebases every
// line on the new file, so memory use drops back after each save.
class TextBuffer {
 public:
  static constexpr uint32_t kMaxFileBytes = 8UL * 1024UL * 1024UL;
  static constexpr uint32_t kMaxLines = 200000;
  static constexpr size_t kMaxUndo = 64;

  enum class Ending : uint8_t { kLf, kCrLf };

  TextBuffer();
  ~TextBuffer();
  TextBuffer(const TextBuffer&) = delete;
  TextBuffer& operator=(const TextBuffer&) = delete;

  // New empty document (one empty line, LF, final newline).
  void reset();

  // Indexing an existing file, in slices: call indexStep() until done.
  void beginIndex(TextSource* source);
  // Returns false on failure (see error()); sets `done` when finished.
  bool indexStep(size_t budgetBytes, bool& done);
  float indexProgress() const;
  const char* error() const { return error_; }

  size_t lineCount() const { return lines_.size(); }
  // Line text without its ending; at most `maxBytes` bytes.
  bool line(size_t index, PString& out, size_t maxBytes = SIZE_MAX);
  uint32_t lineLength(size_t index) const;
  // Document size in bytes as it would be saved.
  uint32_t byteSize() const;

  Ending ending() const { return ending_; }
  bool mixedEndings() const { return mixedEndings_; }
  bool hasBom() const { return bom_; }
  bool finalNewline() const { return finalNewline_; }

  // Editing.  Each call is one undo step unless inside begin/endGroup().
  void replaceLines(size_t index, size_t count, const PVector<PString>& lines);
  void insertLines(size_t index, const PVector<PString>& lines);
  void deleteLines(size_t index, size_t count);
  void beginGroup();
  void endGroup();
  bool undo();
  size_t undoDepth() const { return undo_.size(); }
  bool modified() const { return changes_ != savedChanges_; }

  // Finds `needle` starting at (fromLine, fromColumn), wrapping around once.
  // Columns are byte offsets.  ASCII letters ignore case unless matchCase.
  bool find(const char* needle, bool matchCase, size_t fromLine, size_t fromColumn,
            size_t& foundLine, size_t& foundColumn);
  // Replaces every occurrence (one undo step); returns how many.
  size_t replaceAll(const char* needle, const char* replacement, bool matchCase);

  // Saving: write() streams the document to `sink` and remembers where each
  // line landed.  After the new file replaced the old one, commitSave()
  // rebases on it (clears undo and edits); on failure call abortSave().
  bool write(TextSink& sink);
  void commitSave(TextSource* newSource);
  void abortSave();
  // A save that did not change the source file (e.g. "save as" elsewhere
  // while staying on the old one) only marks the document as unmodified.
  void markSaved() { savedChanges_ = changes_; }

  // Splits `text` at '\n' (dropping '\r'); always yields at least one line.
  static void splitLines(const char* text, size_t length, PVector<PString>& out);

 private:
  struct LineRef {
    uint32_t offset;
    uint32_t length;
    int32_t edit;  // index into edits_, or -1 for a slice of the source
  };
  struct Op {
    uint32_t index;
    uint32_t inserted;
    PVector<LineRef> removed;
  };
  struct Step {
    PVector<Op> ops;
  };
  struct Block {
    uint32_t offset{UINT32_MAX};
    uint32_t length{0};
    uint32_t used{0};
  };
  static constexpr size_t kBlockSize = 4096;
  static constexpr size_t kBlockCount = 6;

  size_t readSource(uint32_t offset, char* out, size_t length);
  const char* blockFor(uint32_t offset, uint32_t& available);
  void applyReplace(size_t index, size_t count, const PVector<PString>& lines);
  void finishLine(uint32_t end, bool hadCr);

  TextSource* source_{nullptr};
  PVector<LineRef> lines_;
  PVector<PString> edits_;
  PVector<Step> undo_;
  PVector<LineRef> pending_;  // line positions in the file being written
  int groupDepth_{0};
  bool groupOpen_{false};
  int32_t changes_{0};
  int32_t savedChanges_{0};
  uint32_t textBytes_{0};  // sum of line lengths

  Ending ending_{Ending::kLf};
  bool mixedEndings_{false};
  bool bom_{false};
  bool finalNewline_{true};

  // Indexing state.
  uint32_t indexPos_{0};
  uint32_t lineStart_{0};
  uint32_t crlfCount_{0};
  uint32_t lfCount_{0};
  bool lastWasCr_{false};
  const char* error_{""};

  char* cache_{nullptr};
  Block blocks_[kBlockCount];
  uint32_t clock_{0};
};
