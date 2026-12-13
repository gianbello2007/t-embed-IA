#include "services/FileOps.h"

#include <SD.h>

#include <algorithm>

#include "hardware/SpiBus.h"
#include "hardware/Storage.h"

namespace {

constexpr size_t kCopyChunk = 8192;

class BusLock {
 public:
  explicit BusLock(SpiBus* bus) : bus_(bus) {
    if (bus_ != nullptr) bus_->lock();
  }
  ~BusLock() {
    if (bus_ != nullptr) bus_->unlock();
  }
  BusLock(const BusLock&) = delete;
  BusLock& operator=(const BusLock&) = delete;

 private:
  SpiBus* bus_;
};

// ASCII case-insensitive search; other bytes must match exactly.
bool containsFolded(const char* haystack, const char* needle) {
  const size_t length = strlen(needle);
  if (length == 0) return true;
  for (const char* p = haystack; *p != '\0'; ++p) {
    if (strncasecmp(p, needle, length) == 0) return true;
  }
  return false;
}

}  // namespace

// ------------------------------------------------------------------ paths

namespace paths {

PString join(const char* directory, const char* name) {
  PString out(directory);
  if (out.empty() || out.back() != '/') out += '/';
  out += name;
  return out;
}

PString parent(const char* path) {
  const char* slash = strrchr(path, '/');
  if (slash == nullptr || slash == path) return PString("/");
  return PString(path, static_cast<size_t>(slash - path));
}

const char* base(const char* path) {
  const char* slash = strrchr(path, '/');
  return slash != nullptr ? slash + 1 : path;
}

const char* extension(const char* path) {
  const char* name = base(path);
  const char* dot = strrchr(name, '.');
  if (dot == nullptr || dot == name) return "";
  return dot + 1;
}

bool validName(const char* name) {
  const size_t length = strlen(name);
  if (length == 0 || length > 96) return false;
  if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return false;
  if (name[length - 1] == ' ' || name[length - 1] == '.') return false;
  for (const char* c = name; *c != '\0'; ++c) {
    const uint8_t b = static_cast<uint8_t>(*c);
    if (b < 0x20 || b == 0x7F) return false;
    if (strchr("/\\:*?\"<>|", *c) != nullptr) return false;
  }
  return true;
}

bool within(const char* path, const char* ancestor) {
  const size_t length = strlen(ancestor);
  if (strncmp(path, ancestor, length) != 0) return false;
  if (length == 1 && ancestor[0] == '/') return true;
  return path[length] == '\0' || path[length] == '/';
}

}  // namespace paths

// ------------------------------------------------------------------ FileOps

void FileOps::begin(Storage& storage, SpiBus& bus) {
  storage_ = &storage;
  bus_ = &bus;
}

bool FileOps::available() const {
  return storage_ != nullptr && storage_->isMounted();
}

bool FileOps::list(const char* directory, PVector<DirEntry>& out, SortMode sort,
                   size_t maxEntries) {
  out.clear();
  if (!available()) return false;
  bool ok = false;
  {
    BusLock lock(bus_);
    File dir = SD.open(directory);
    ok = dir && dir.isDirectory();
    while (ok && out.size() < maxEntries) {
      File file = dir.openNextFile();
      if (!file) break;
      const char* name = file.name();
      if (name[0] != '.') {
        DirEntry entry;
        entry.name.assign(name);
        entry.directory = file.isDirectory();
        entry.size = entry.directory ? 0 : static_cast<uint32_t>(file.size());
        entry.modified = file.getLastWrite();
        out.push_back(std::move(entry));
      }
      file.close();
    }
    if (dir) dir.close();
  }
  std::sort(out.begin(), out.end(), [sort](const DirEntry& a, const DirEntry& b) {
    if (a.directory != b.directory) return a.directory;
    if (sort == SortMode::kSize && !a.directory && a.size != b.size) return a.size > b.size;
    if (sort == SortMode::kDate && a.modified != b.modified) return a.modified > b.modified;
    return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
  });
  return ok;
}

bool FileOps::stat(const char* path, DirEntry& out) {
  if (!available()) return false;
  BusLock lock(bus_);
  File file = SD.open(path);
  if (!file) return false;
  out.name.assign(paths::base(path));
  out.directory = file.isDirectory();
  out.size = out.directory ? 0 : static_cast<uint32_t>(file.size());
  out.modified = file.getLastWrite();
  file.close();
  return true;
}

bool FileOps::existsLocked(const char* path) {
  return SD.exists(path);
}

bool FileOps::exists(const char* path) {
  if (!available()) return false;
  BusLock lock(bus_);
  return existsLocked(path);
}

bool FileOps::makeDirectory(const char* path) {
  if (!available()) return false;
  BusLock lock(bus_);
  return !existsLocked(path) && SD.mkdir(path);
}

bool FileOps::createFile(const char* path, const char* content) {
  if (!available()) return false;
  BusLock lock(bus_);
  File file = SD.open(path, FILE_WRITE);
  if (!file) return false;
  const size_t length = strlen(content);
  const bool ok = file.write(reinterpret_cast<const uint8_t*>(content), length) == length;
  file.close();
  return ok;
}

bool FileOps::rename(const char* from, const char* to) {
  if (!available() || isProtected(from)) return false;
  BusLock lock(bus_);
  if (existsLocked(to)) return false;
  return SD.rename(from, to);
}

bool FileOps::removeFile(const char* path) {
  if (!available() || isProtected(path)) return false;
  BusLock lock(bus_);
  return SD.remove(path);
}

PString FileOps::uniqueName(const char* directory, const char* name) {
  PString candidate = paths::join(directory, name);
  if (!available()) return candidate;
  BusLock lock(bus_);
  if (!existsLocked(candidate.c_str())) return candidate;
  const char* dot = strrchr(name, '.');
  const size_t stem = dot != nullptr && dot != name ? static_cast<size_t>(dot - name) : strlen(name);
  for (int n = 2; n < 1000; ++n) {
    PString attempt(name, stem);
    char suffix[12];
    snprintf(suffix, sizeof(suffix), " (%d)", n);
    attempt += suffix;
    if (stem < strlen(name)) attempt += name + stem;
    candidate = paths::join(directory, attempt.c_str());
    if (!existsLocked(candidate.c_str())) return candidate;
  }
  return candidate;
}

uint64_t FileOps::freeBytes() const {
  if (!available()) return 0;
  BusLock lock(bus_);
  const uint64_t total = SD.totalBytes();
  const uint64_t used = SD.usedBytes();
  return total > used ? total - used : 0;
}

uint64_t FileOps::totalBytes() const {
  if (!available()) return 0;
  BusLock lock(bus_);
  return SD.totalBytes();
}

bool FileOps::isProtected(const char* path) const {
  return Storage::isSystemPath(path);
}

bool FileOps::commitReplace(const char* temp, const char* target) {
  if (!available()) return false;
  BusLock lock(bus_);
  File journal = SD.open(kJournal, FILE_WRITE);
  if (!journal) return false;
  journal.printf("%s\n%s\n", temp, target);
  journal.close();
  if (existsLocked(target) && !SD.remove(target)) {
    SD.remove(kJournal);
    return false;
  }
  const bool ok = SD.rename(temp, target);
  SD.remove(kJournal);
  return ok;
}

void FileOps::recover() {
  if (!available()) return;
  BusLock lock(bus_);
  if (existsLocked(kJournal)) {
    File journal = SD.open(kJournal);
    String temp = journal.readStringUntil('\n');
    String target = journal.readStringUntil('\n');
    journal.close();
    if (temp.length() > 0 && target.length() > 0 && existsLocked(temp.c_str())) {
      if (existsLocked(target.c_str())) SD.remove(target.c_str());
      SD.rename(temp.c_str(), target.c_str());
      Serial.printf("MicroSD: gravação interrompida concluída (%s)\n", target.c_str());
    }
    SD.remove(kJournal);
  }

  // Chats are saved as <id>.tmp then renamed; finish an interrupted rename.
  File chats = SD.open("/T-EMBED-AI/CHATS");
  if (chats && chats.isDirectory()) {
    PVector<PString> leftovers;
    for (File file = chats.openNextFile(); file; file = chats.openNextFile()) {
      const char* name = file.name();
      const size_t length = strlen(name);
      if (!file.isDirectory() && length > 4 && strcmp(name + length - 4, ".tmp") == 0) {
        leftovers.emplace_back(name);
      }
      file.close();
    }
    chats.close();
    for (const PString& name : leftovers) {
      PString temp = paths::join("/T-EMBED-AI/CHATS", name.c_str());
      PString final = temp.substr(0, temp.size() - 4);
      final += ".jsonl";
      if (existsLocked(final.c_str())) {
        SD.remove(temp.c_str());
      } else {
        SD.rename(temp.c_str(), final.c_str());
      }
    }
  } else if (chats) {
    chats.close();
  }

  emptyDirectoryLocked(kTempDirectory, 0);
}

void FileOps::emptyDirectoryLocked(const char* path, uint8_t depth) {
  if (depth > 6) return;
  File dir = SD.open(path);
  if (!dir || !dir.isDirectory()) return;
  PVector<PString> files;
  PVector<PString> folders;
  for (File file = dir.openNextFile(); file; file = dir.openNextFile()) {
    PString child = paths::join(path, file.name());
    (file.isDirectory() ? folders : files).push_back(std::move(child));
    file.close();
    if (files.size() + folders.size() > 500) break;
  }
  dir.close();
  for (const PString& file : files) SD.remove(file.c_str());
  for (const PString& folder : folders) {
    emptyDirectoryLocked(folder.c_str(), depth + 1);
    SD.rmdir(folder.c_str());
  }
}

bool FileOps::readText(const char* path, PString& out, size_t maxBytes) {
  out.clear();
  if (!available()) return false;
  BusLock lock(bus_);
  File file = SD.open(path);
  if (!file || file.isDirectory()) return false;
  const size_t size = std::min<size_t>(file.size(), maxBytes);
  out.resize(size);
  const size_t got = file.read(reinterpret_cast<uint8_t*>(&out[0]), size);
  out.resize(got);
  file.close();
  return true;
}

bool FileOps::readRange(const char* path, uint32_t offset, size_t maxBytes, PString& out) {
  out.clear();
  if (!available()) return false;
  BusLock lock(bus_);
  File file = SD.open(path);
  if (!file || file.isDirectory()) return false;
  const uint32_t size = static_cast<uint32_t>(file.size());
  if (offset >= size || !file.seek(offset)) {
    file.close();
    return offset == size;
  }
  const size_t length = std::min<size_t>(size - offset, maxBytes);
  out.resize(length);
  const size_t got = file.read(reinterpret_cast<uint8_t*>(&out[0]), length);
  out.resize(got);
  file.close();
  return true;
}

bool FileOps::writeText(const char* path, const char* data, size_t length) {
  if (!available()) return false;
  PString temp(path);
  temp += ".tmp";
  {
    BusLock lock(bus_);
    File file = SD.open(temp.c_str(), FILE_WRITE);
    if (!file) return false;
    const bool ok = file.write(reinterpret_cast<const uint8_t*>(data), length) == length;
    file.close();
    if (!ok) {
      SD.remove(temp.c_str());
      return false;
    }
  }
  return commitReplace(temp.c_str(), path);
}

// ------------------------------------------------------------------ FileJob

void FileJob::begin(FileOps& ops) {
  ops_ = &ops;
}

void FileJob::reset() {
  if (copying_) {
    BusLock lock(&ops_->bus());
    in_.close();
    out_.close();
    copying_ = false;
  }
  kind_ = Kind::kNone;
  phase_ = Phase::kIdle;
  items_.clear();
  items_.shrink_to_fit();
  pending_.clear();
  results_.clear();
  itemsDone_ = filesTotal_ = foldersTotal_ = 0;
  bytesTotal_ = bytesDone_ = 0;
  cancelRequested_ = false;
  error_ = "";
}

bool FileJob::startCommon(Kind kind, const char* source) {
  if (ops_ == nullptr || active()) return false;
  reset();
  if (!ops_->available()) {
    error_ = "MicroSD indisponível";
    phase_ = Phase::kFailed;
    return false;
  }
  kind_ = kind;
  source_.assign(source);
  target_.clear();
  phase_ = Phase::kPlanning;
  return true;
}

bool FileJob::startCopy(const char* source, const char* targetDirectory) {
  if (paths::within(targetDirectory, source)) {
    error_ = "Destino dentro da origem";
    phase_ = Phase::kFailed;
    return false;
  }
  if (!startCommon(Kind::kCopy, source)) return false;
  target_ = ops_->uniqueName(targetDirectory, paths::base(source));
  return true;
}

bool FileJob::startMove(const char* source, const char* targetDirectory) {
  if (ops_ != nullptr && ops_->isProtected(source)) {
    error_ = "Pasta do sistema";
    phase_ = Phase::kFailed;
    return false;
  }
  if (paths::within(targetDirectory, source)) {
    error_ = "Destino dentro da origem";
    phase_ = Phase::kFailed;
    return false;
  }
  if (!startCommon(Kind::kMove, source)) return false;
  target_ = ops_->uniqueName(targetDirectory, paths::base(source));
  // A rename within the same card is instant, also for folders.
  if (!ops_->rename(source, target_.c_str())) {
    fail("Não foi possível mover");
    return false;
  }
  phase_ = Phase::kDone;
  return true;
}

bool FileJob::startDelete(const char* path) {
  if (ops_ != nullptr && ops_->isProtected(path)) {
    error_ = "Pasta do sistema";
    phase_ = Phase::kFailed;
    return false;
  }
  return startCommon(Kind::kDelete, path);
}

bool FileJob::startMeasure(const char* path) {
  return startCommon(Kind::kMeasure, path);
}

bool FileJob::startSearch(const char* root, const char* query) {
  if (!startCommon(Kind::kSearch, root)) return false;
  query_.assign(query);
  return true;
}

float FileJob::progress() const {
  if (phase_ == Phase::kDone) return 1.0f;
  if (phase_ != Phase::kRunning) return 0.0f;
  if (bytesTotal_ > 0) return static_cast<float>(bytesDone_) / static_cast<float>(bytesTotal_);
  if (items_.empty()) return 0.0f;
  return static_cast<float>(itemsDone_) / static_cast<float>(items_.size());
}

void FileJob::fail(const char* why) {
  error_ = why;
  phase_ = Phase::kFailed;
}

void FileJob::finishCancelled() {
  if (copying_) {
    BusLock lock(&ops_->bus());
    in_.close();
    out_.close();
    copying_ = false;
    // Leave no half-written file behind.
    const Item& item = items_[itemsDone_];
    SD.remove(mapped(item.path).c_str());
  }
  error_ = "Cancelado";
  phase_ = Phase::kCancelled;
}

PString FileJob::mapped(const PString& path) const {
  PString out = target_;
  out += path.substr(source_.size());
  return out;
}

void FileJob::step(uint32_t budgetMs) {
  if (!active()) return;
  const uint32_t deadline = millis() + budgetMs;
  if (cancelRequested_) {
    finishCancelled();
    return;
  }
  if (phase_ == Phase::kPlanning) plan(deadline);
  if (phase_ == Phase::kRunning) run(deadline);
}

void FileJob::plan(uint32_t deadline) {
  SpiBus& bus = ops_->bus();
  if (items_.empty() && pending_.empty()) {
    // Root of the walk.
    DirEntry root;
    if (!ops_->stat(source_.c_str(), root)) {
      fail("Item não encontrado");
      return;
    }
    if (kind_ != Kind::kSearch) {
      Item item;
      item.path = source_;
      item.size = root.size;
      item.directory = root.directory;
      items_.push_back(std::move(item));
      if (root.directory) {
        ++foldersTotal_;
      } else {
        ++filesTotal_;
        bytesTotal_ += root.size;
      }
    }
    if (root.directory) pending_.push_back(source_);
  }

  while (!pending_.empty() && static_cast<int32_t>(millis() - deadline) < 0) {
    PString folder = std::move(pending_.back());
    pending_.pop_back();
    bus.lock();
    File dir = SD.open(folder.c_str());
    if (dir && dir.isDirectory()) {
      for (File file = dir.openNextFile(); file; file = dir.openNextFile()) {
        const char* name = file.name();
        Item item;
        item.path = paths::join(folder.c_str(), name);
        item.directory = file.isDirectory();
        item.size = item.directory ? 0 : static_cast<uint32_t>(file.size());
        file.close();
        if (item.directory) pending_.push_back(item.path);
        if (kind_ == Kind::kSearch) {
          if (name[0] != '.' && containsFolded(name, query_.c_str()) && results_.size() < kMaxResults) {
            results_.push_back(item.path);
          }
          continue;
        }
        if (item.directory) {
          ++foldersTotal_;
        } else {
          ++filesTotal_;
          bytesTotal_ += item.size;
        }
        items_.push_back(std::move(item));
        if (items_.size() > kMaxItems) break;
      }
    }
    if (dir) dir.close();
    bus.unlock();
    if (items_.size() > kMaxItems) {
      fail("Itens demais (limite de 5000)");
      return;
    }
    if (cancelRequested_) {
      finishCancelled();
      return;
    }
  }
  if (!pending_.empty()) return;

  switch (kind_) {
    case Kind::kSearch:
    case Kind::kMeasure:
      phase_ = Phase::kDone;
      return;
    case Kind::kCopy:
      if (bytesTotal_ + 65536 > ops_->freeBytes()) {
        fail("Espaço insuficiente no MicroSD");
        return;
      }
      break;
    default:
      break;
  }
  itemsDone_ = 0;
  phase_ = Phase::kRunning;
}

bool FileJob::copyStep(const Item& item, uint32_t deadline) {
  SpiBus& bus = ops_->bus();
  if (buffer_ == nullptr) buffer_ = static_cast<uint8_t*>(psramAlloc(kCopyChunk));
  if (buffer_ == nullptr) {
    fail("Sem memória");
    return false;
  }
  if (!copying_) {
    BusLock lock(&bus);
    in_ = SD.open(item.path.c_str(), FILE_READ);
    out_ = SD.open(mapped(item.path).c_str(), FILE_WRITE);
    if (!in_ || !out_) {
      if (in_) in_.close();
      if (out_) out_.close();
      fail("Não foi possível copiar um arquivo");
      return false;
    }
    copying_ = true;
  }
  while (static_cast<int32_t>(millis() - deadline) < 0) {
    BusLock lock(&bus);
    const size_t got = in_.read(buffer_, kCopyChunk);
    if (got == 0) {
      in_.close();
      out_.close();
      copying_ = false;
      return true;  // file done
    }
    if (out_.write(buffer_, got) != got) {
      in_.close();
      out_.close();
      copying_ = false;
      SD.remove(mapped(item.path).c_str());
      fail("Falha ao gravar (cartão cheio?)");
      return false;
    }
    bytesDone_ += got;
  }
  return false;  // continue next slice
}

void FileJob::run(uint32_t deadline) {
  SpiBus& bus = ops_->bus();
  if (kind_ == Kind::kCopy) {
    while (itemsDone_ < items_.size() && static_cast<int32_t>(millis() - deadline) < 0) {
      const Item& item = items_[itemsDone_];
      if (item.directory) {
        BusLock lock(&bus);
        const PString folder = mapped(item.path);
        if (!SD.exists(folder.c_str()) && !SD.mkdir(folder.c_str())) {
          fail("Não foi possível criar a pasta");
          return;
        }
        ++itemsDone_;
        continue;
      }
      if (!copyStep(item, deadline)) {
        if (phase_ == Phase::kFailed) return;
        break;  // out of time mid-file
      }
      ++itemsDone_;
      if (cancelRequested_) {
        finishCancelled();
        return;
      }
    }
  } else if (kind_ == Kind::kDelete) {
    // Children come after their folder in the plan: delete back to front.
    while (itemsDone_ < items_.size() && static_cast<int32_t>(millis() - deadline) < 0) {
      const Item& item = items_[items_.size() - 1 - itemsDone_];
      BusLock lock(&bus);
      const bool ok = item.directory ? SD.rmdir(item.path.c_str()) : SD.remove(item.path.c_str());
      if (!ok) {
        fail("Não foi possível apagar um item");
        return;
      }
      ++itemsDone_;
      if (cancelRequested_) {
        error_ = "Cancelado (parte já foi apagada)";
        phase_ = Phase::kCancelled;
        return;
      }
    }
  }
  if (itemsDone_ >= items_.size()) phase_ = Phase::kDone;
}
