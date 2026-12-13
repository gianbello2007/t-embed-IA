#include "editor/TextBuffer.h"

#include <ctype.h>
#include <string.h>

#include <algorithm>

namespace {

bool equalFolded(const char* a, const char* b, size_t length, bool matchCase) {
  if (matchCase) return memcmp(a, b, length) == 0;
  for (size_t i = 0; i < length; ++i) {
    const unsigned char x = static_cast<unsigned char>(a[i]);
    const unsigned char y = static_cast<unsigned char>(b[i]);
    if (x == y) continue;
    if (x < 0x80 && y < 0x80 && tolower(x) == tolower(y)) continue;
    return false;
  }
  return true;
}

// Byte offset of `needle` in `text` at or after `from`, or SIZE_MAX.
size_t findIn(const PString& text, const char* needle, size_t needleLength, size_t from,
              bool matchCase) {
  if (needleLength == 0 || text.size() < needleLength) return SIZE_MAX;
  for (size_t i = from; i + needleLength <= text.size(); ++i) {
    if (equalFolded(text.data() + i, needle, needleLength, matchCase)) return i;
  }
  return SIZE_MAX;
}

}  // namespace

TextBuffer::TextBuffer() {
  cache_ = static_cast<char*>(psramAlloc(kBlockSize * kBlockCount));
  reset();
}

TextBuffer::~TextBuffer() {
  if (cache_ != nullptr) heap_caps_free(cache_);
}

void TextBuffer::reset() {
  source_ = nullptr;
  lines_.clear();
  edits_.clear();
  undo_.clear();
  pending_.clear();
  groupDepth_ = 0;
  groupOpen_ = false;
  changes_ = savedChanges_ = 0;
  textBytes_ = 0;
  ending_ = Ending::kLf;
  mixedEndings_ = false;
  bom_ = false;
  finalNewline_ = true;
  error_ = "";
  for (Block& block : blocks_) block = Block{};
  edits_.emplace_back();
  lines_.push_back(LineRef{0, 0, 0});
}

// ------------------------------------------------------------------ index

void TextBuffer::beginIndex(TextSource* source) {
  reset();
  lines_.clear();
  edits_.clear();
  source_ = source;
  finalNewline_ = false;
  indexPos_ = 0;
  lineStart_ = 0;
  crlfCount_ = lfCount_ = 0;
  lastWasCr_ = false;
}

float TextBuffer::indexProgress() const {
  if (source_ == nullptr || source_->size() == 0) return 1.0f;
  return static_cast<float>(indexPos_) / static_cast<float>(source_->size());
}

void TextBuffer::finishLine(uint32_t end, bool hadCr) {
  const uint32_t length = end - lineStart_ - (hadCr ? 1 : 0);
  lines_.push_back(LineRef{lineStart_, length, -1});
  textBytes_ += length;
}

bool TextBuffer::indexStep(size_t budgetBytes, bool& done) {
  done = false;
  if (source_ == nullptr) {
    error_ = "Sem arquivo";
    return false;
  }
  const uint32_t size = source_->size();
  if (size > kMaxFileBytes) {
    error_ = "Arquivo acima de 8 MB";
    return false;
  }
  char chunk[512];
  size_t budget = budgetBytes;
  while (indexPos_ < size && budget > 0) {
    const size_t want = std::min<size_t>(sizeof(chunk), size - indexPos_);
    const size_t got = source_->read(indexPos_, chunk, want);
    if (got == 0) {
      error_ = "Falha de leitura no MicroSD";
      return false;
    }
    for (size_t i = 0; i < got; ++i) {
      const uint32_t pos = indexPos_ + static_cast<uint32_t>(i);
      const char c = chunk[i];
      if (c == '\0') {
        error_ = "Arquivo binário: o editor abre só texto";
        return false;
      }
      if (pos == 2 && indexPos_ == 0 && got >= 3 && static_cast<uint8_t>(chunk[0]) == 0xEF &&
          static_cast<uint8_t>(chunk[1]) == 0xBB && static_cast<uint8_t>(chunk[2]) == 0xBF) {
        bom_ = true;
        lineStart_ = 3;
        lastWasCr_ = false;
        continue;
      }
      if (c == '\n') {
        finishLine(pos, lastWasCr_);
        if (lastWasCr_) {
          ++crlfCount_;
        } else {
          ++lfCount_;
        }
        lineStart_ = pos + 1;
        if (lines_.size() > kMaxLines) {
          error_ = "Linhas demais (limite de 200 mil)";
          return false;
        }
      }
      lastWasCr_ = c == '\r';
    }
    indexPos_ += static_cast<uint32_t>(got);
    budget = got >= budget ? 0 : budget - got;
  }
  if (indexPos_ < size) return true;

  if (lineStart_ < size) {
    // Last line without a final newline.
    const uint32_t length = size - lineStart_;
    lines_.push_back(LineRef{lineStart_, length, -1});
    textBytes_ += length;
    finalNewline_ = false;
  } else {
    finalNewline_ = !lines_.empty();
    if (lines_.empty()) {
      edits_.emplace_back();
      lines_.push_back(LineRef{0, 0, 0});
    }
  }
  ending_ = crlfCount_ > lfCount_ ? Ending::kCrLf : Ending::kLf;
  mixedEndings_ = crlfCount_ > 0 && lfCount_ > 0;
  done = true;
  return true;
}

// ------------------------------------------------------------------ reading

const char* TextBuffer::blockFor(uint32_t offset, uint32_t& available) {
  available = 0;
  if (cache_ == nullptr || source_ == nullptr) return nullptr;
  const uint32_t aligned = offset - offset % kBlockSize;
  size_t slot = kBlockCount;
  for (size_t i = 0; i < kBlockCount; ++i) {
    if (blocks_[i].offset == aligned) {
      slot = i;
      break;
    }
  }
  if (slot == kBlockCount) {
    slot = 0;
    for (size_t i = 1; i < kBlockCount; ++i) {
      if (blocks_[i].used < blocks_[slot].used) slot = i;
    }
    blocks_[slot].offset = aligned;
    blocks_[slot].length =
        static_cast<uint32_t>(source_->read(aligned, cache_ + slot * kBlockSize, kBlockSize));
  }
  Block& block = blocks_[slot];
  block.used = ++clock_;
  const uint32_t inside = offset - aligned;
  if (inside >= block.length) return nullptr;
  available = block.length - inside;
  return cache_ + slot * kBlockSize + inside;
}

size_t TextBuffer::readSource(uint32_t offset, char* out, size_t length) {
  size_t done = 0;
  while (done < length) {
    uint32_t available = 0;
    const char* data = blockFor(offset + static_cast<uint32_t>(done), available);
    if (data == nullptr || available == 0) break;
    const size_t n = std::min<size_t>(available, length - done);
    memcpy(out + done, data, n);
    done += n;
  }
  return done;
}

bool TextBuffer::line(size_t index, PString& out, size_t maxBytes) {
  out.clear();
  if (index >= lines_.size()) return false;
  const LineRef& ref = lines_[index];
  if (ref.edit >= 0) {
    const PString& text = edits_[static_cast<size_t>(ref.edit)];
    out.assign(text, 0, std::min(text.size(), maxBytes));
    return true;
  }
  const size_t length = std::min<size_t>(ref.length, maxBytes);
  out.resize(length);
  const size_t got = length == 0 ? 0 : readSource(ref.offset, &out[0], length);
  out.resize(got);
  return got == length;
}

uint32_t TextBuffer::lineLength(size_t index) const {
  if (index >= lines_.size()) return 0;
  const LineRef& ref = lines_[index];
  return ref.edit >= 0 ? static_cast<uint32_t>(edits_[static_cast<size_t>(ref.edit)].size())
                       : ref.length;
}

uint32_t TextBuffer::byteSize() const {
  const uint32_t endingBytes = ending_ == Ending::kCrLf ? 2 : 1;
  const uint32_t endings = static_cast<uint32_t>(lines_.size() - 1) + (finalNewline_ ? 1 : 0);
  return (bom_ ? 3 : 0) + textBytes_ + endings * endingBytes;
}

// ------------------------------------------------------------------ editing

void TextBuffer::applyReplace(size_t index, size_t count, const PVector<PString>& lines) {
  for (size_t i = index; i < index + count; ++i) textBytes_ -= lineLength(i);
  lines_.erase(lines_.begin() + static_cast<ptrdiff_t>(index),
               lines_.begin() + static_cast<ptrdiff_t>(index + count));
  PVector<LineRef> refs;
  refs.reserve(lines.size());
  for (const PString& text : lines) {
    edits_.push_back(text);
    refs.push_back(LineRef{0, static_cast<uint32_t>(text.size()),
                           static_cast<int32_t>(edits_.size() - 1)});
    textBytes_ += static_cast<uint32_t>(text.size());
  }
  lines_.insert(lines_.begin() + static_cast<ptrdiff_t>(index), refs.begin(), refs.end());
}

void TextBuffer::replaceLines(size_t index, size_t count, const PVector<PString>& lines) {
  if (index > lines_.size()) return;
  count = std::min(count, lines_.size() - index);
  if (count == 0 && lines.empty()) return;

  // The document always keeps at least one line.
  PVector<PString> keepOne;
  const PVector<PString>* replacement = &lines;
  if (lines.empty() && count == lines_.size()) {
    keepOne.emplace_back();
    replacement = &keepOne;
  }

  Op op;
  op.index = static_cast<uint32_t>(index);
  op.inserted = static_cast<uint32_t>(replacement->size());
  op.removed.assign(lines_.begin() + static_cast<ptrdiff_t>(index),
                    lines_.begin() + static_cast<ptrdiff_t>(index + count));
  applyReplace(index, count, *replacement);

  if (groupDepth_ > 0 && groupOpen_) {
    undo_.back().ops.push_back(std::move(op));
    return;
  }
  Step step;
  step.ops.push_back(std::move(op));
  undo_.push_back(std::move(step));
  if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
  ++changes_;
  if (groupDepth_ > 0) groupOpen_ = true;
}

void TextBuffer::insertLines(size_t index, const PVector<PString>& lines) {
  replaceLines(index, 0, lines);
}

void TextBuffer::deleteLines(size_t index, size_t count) {
  replaceLines(index, count, PVector<PString>());
}

void TextBuffer::beginGroup() {
  if (groupDepth_++ == 0) groupOpen_ = false;
}

void TextBuffer::endGroup() {
  if (groupDepth_ > 0 && --groupDepth_ == 0) groupOpen_ = false;
}

bool TextBuffer::undo() {
  if (undo_.empty()) return false;
  Step step = std::move(undo_.back());
  undo_.pop_back();
  for (size_t i = step.ops.size(); i-- > 0;) {
    Op& op = step.ops[i];
    for (size_t k = op.index; k < op.index + op.inserted; ++k) textBytes_ -= lineLength(k);
    lines_.erase(lines_.begin() + op.index, lines_.begin() + op.index + op.inserted);
    lines_.insert(lines_.begin() + op.index, op.removed.begin(), op.removed.end());
    for (size_t k = op.index; k < op.index + op.removed.size(); ++k) textBytes_ += lineLength(k);
  }
  --changes_;
  return true;
}

// ------------------------------------------------------------------ search

bool TextBuffer::find(const char* needle, bool matchCase, size_t fromLine, size_t fromColumn,
                      size_t& foundLine, size_t& foundColumn) {
  const size_t needleLength = strlen(needle);
  if (needleLength == 0 || lines_.empty()) return false;
  fromLine = std::min(fromLine, lines_.size() - 1);
  PString text;
  for (size_t n = 0; n <= lines_.size(); ++n) {
    const size_t index = (fromLine + n) % lines_.size();
    line(index, text);
    const size_t start = n == 0 ? fromColumn : 0;
    const size_t at = findIn(text, needle, needleLength, start, matchCase);
    if (at != SIZE_MAX && !(n == lines_.size() && at >= fromColumn)) {
      foundLine = index;
      foundColumn = at;
      return true;
    }
  }
  return false;
}

size_t TextBuffer::replaceAll(const char* needle, const char* replacement, bool matchCase) {
  const size_t needleLength = strlen(needle);
  if (needleLength == 0) return 0;
  size_t total = 0;
  PString text;
  PVector<PString> changed(1);
  beginGroup();
  for (size_t i = 0; i < lines_.size(); ++i) {
    line(i, text);
    size_t at = findIn(text, needle, needleLength, 0, matchCase);
    if (at == SIZE_MAX) continue;
    PString& out = changed[0];
    out.clear();
    size_t from = 0;
    while (at != SIZE_MAX) {
      out.append(text, from, at - from);
      out += replacement;
      from = at + needleLength;
      ++total;
      at = findIn(text, needle, needleLength, from, matchCase);
    }
    out.append(text, from, PString::npos);
    replaceLines(i, 1, changed);
  }
  endGroup();
  return total;
}

// ------------------------------------------------------------------ saving

bool TextBuffer::write(TextSink& sink) {
  pending_.clear();
  pending_.reserve(lines_.size());
  const char* ending = ending_ == Ending::kCrLf ? "\r\n" : "\n";
  const uint32_t endingLength = ending_ == Ending::kCrLf ? 2 : 1;
  uint32_t position = 0;
  if (bom_) {
    if (!sink.write("\xEF\xBB\xBF", 3)) return false;
    position = 3;
  }
  char chunk[512];
  for (size_t i = 0; i < lines_.size(); ++i) {
    const LineRef& ref = lines_[i];
    const uint32_t length = lineLength(i);
    if (ref.edit >= 0) {
      const PString& text = edits_[static_cast<size_t>(ref.edit)];
      if (length > 0 && !sink.write(text.data(), length)) return false;
    } else {
      uint32_t done = 0;
      while (done < length) {
        const size_t n = std::min<size_t>(sizeof(chunk), length - done);
        if (readSource(ref.offset + done, chunk, n) != n) return false;
        if (!sink.write(chunk, n)) return false;
        done += static_cast<uint32_t>(n);
      }
    }
    pending_.push_back(LineRef{position, length, -1});
    position += length;
    if (i + 1 < lines_.size() || finalNewline_) {
      if (!sink.write(ending, endingLength)) return false;
      position += endingLength;
    }
  }
  return true;
}

void TextBuffer::commitSave(TextSource* newSource) {
  source_ = newSource;
  lines_ = std::move(pending_);
  pending_ = PVector<LineRef>();
  edits_.clear();
  edits_.shrink_to_fit();
  undo_.clear();
  for (Block& block : blocks_) block = Block{};
  changes_ = savedChanges_ = 0;
  mixedEndings_ = false;
}

void TextBuffer::abortSave() {
  pending_.clear();
}

void TextBuffer::splitLines(const char* text, size_t length, PVector<PString>& out) {
  out.clear();
  size_t start = 0;
  for (size_t i = 0; i < length; ++i) {
    if (text[i] != '\n') continue;
    size_t end = i;
    if (end > start && text[end - 1] == '\r') --end;
    out.emplace_back(text + start, end - start);
    start = i + 1;
  }
  out.emplace_back(text + start, length - start);
}
