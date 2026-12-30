#include "ui/FilePicker.h"

#include <SD.h>

#include <algorithm>

#include "core/AppManager.h"
#include "hardware/SpiBus.h"
#include "hardware/Storage.h"

void FilePicker::open(const char* title, const char* startDirectory, Filter filter, Done done) {
  title_ = title;
  start_.assign(startDirectory != nullptr ? startDirectory : "/");
  filter_ = std::move(filter);
  done_ = std::move(done);
  folderDone_ = nullptr;
  folderMode_ = false;
}

void FilePicker::openFolder(const char* title, const char* startDirectory, FolderDone done) {
  title_ = title;
  start_.assign(startDirectory != nullptr ? startDirectory : "/");
  filter_ = [](const char*) { return false; };
  done_ = nullptr;
  folderDone_ = std::move(done);
  folderMode_ = true;
}

uint16_t FilePicker::extraRows() const {
  return static_cast<uint16_t>((folderMode_ ? 1 : 0) + (directory_ == "/" ? 0 : 1));
}

void FilePicker::onEnter() {
  load(start_.c_str());
}

bool FilePicker::readDirectory(Services& services, const char* path, const Filter& filter,
                               PVector<Entry>& out, size_t maxEntries) {
  out.clear();
  if (services.storage == nullptr || !services.storage->isMounted()) return false;
  services.spi->lock();
  File dir = SD.open(path);
  bool ok = dir && dir.isDirectory();
  while (ok && out.size() < maxEntries) {
    File file = dir.openNextFile();
    if (!file) break;
    const char* name = file.name();
    if (name[0] != '.') {
      const bool directory = file.isDirectory();
      if (directory || !filter || filter(name)) {
        Entry entry;
        entry.name.assign(name);
        entry.directory = directory;
        entry.size = directory ? 0 : static_cast<uint32_t>(file.size());
        out.push_back(std::move(entry));
      }
    }
    file.close();
  }
  if (dir) dir.close();
  services.spi->unlock();
  std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
    if (a.directory != b.directory) return a.directory;
    return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
  });
  return ok;
}

void FilePicker::formatSize(uint32_t bytes, char* out, size_t size) {
  if (bytes < 1024) {
    snprintf(out, size, "%lu B", static_cast<unsigned long>(bytes));
  } else if (bytes < 1024UL * 1024UL) {
    snprintf(out, size, "%.1f KB", bytes / 1024.0f);
  } else {
    snprintf(out, size, "%.1f MB", bytes / (1024.0f * 1024.0f));
  }
}

void FilePicker::load(const char* path) {
  directory_.assign(path);
  if (directory_.empty()) directory_.assign("/");
  error_ = !readDirectory(*services_, directory_.c_str(), filter_, entries_);
  list_.reset(static_cast<uint16_t>(entries_.size() + extraRows()));
  invalidate();
}

void FilePicker::goUp() {
  const size_t slash = directory_.find_last_of('/');
  if (slash == PString::npos || slash == 0) {
    load("/");
  } else {
    PString parent = directory_.substr(0, slash);
    load(parent.c_str());
  }
}

bool FilePicker::handle(const InputEvent& event) {
  if (list_.handle(event)) {
    invalidate();
    return true;
  }
  const bool root = directory_ == "/";
  if (event.type == InputEventType::kPrimaryClick) {
    uint16_t index = list_.selected();
    if (folderMode_) {
      if (index == 0) {
        FolderDone done = folderDone_;
        const PString chosen = directory_;
        services_->apps->pop();
        if (done) done(chosen);
        return true;
      }
      --index;
    }
    if (!root) {
      if (index == 0) {
        goUp();
        return true;
      }
      --index;
    }
    if (index >= entries_.size()) return true;
    const Entry& entry = entries_[index];
    PString path = directory_;
    if (path.back() != '/') path += '/';
    path += entry.name;
    if (entry.directory) {
      load(path.c_str());
      return true;
    }
    Done done = done_;
    const uint32_t size = entry.size;
    services_->apps->pop();
    if (done) done(path, size);
    return true;
  }
  if (event.type == InputEventType::kBackClick && !root) {
    goUp();
    return true;
  }
  return false;
}

void FilePicker::draw(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  gfx.icon(Icon::kFolder, theme::kPadding + 6, theme::kContentTop + 9, 12, theme::kTextFaint);
  gfx.textFit(directory_.c_str(), theme::kPadding + 18, theme::kContentTop + 2, theme::kWidth - 42,
              Font::kSmall, theme::kTextMuted);
  if (error_) {
    gfx.text("MicroSD indisponível", theme::kWidth / 2, 90, Font::kBody, theme::kWarning, TC_DATUM);
    return;
  }
  const bool root = directory_ == "/";
  if (entries_.empty() && root && !folderMode_) {
    gfx.text("Nenhum arquivo compatível", theme::kWidth / 2, 90, Font::kBody, theme::kTextMuted,
             TC_DATUM);
    return;
  }
  list_.draw(gfx, theme::kContentTop + 18, theme::kContentHeight - 18,
             [this, root](uint16_t i, char* s, size_t n) {
               ListRow r;
               r.hasIcon = true;
               if (folderMode_) {
                 if (i == 0) {
                   r.title = "Escolher esta pasta";
                   r.icon = Icon::kCheck;
                   r.titleColor = theme::kAccent;
                   return r;
                 }
                 --i;
               }
               if (!root && i == 0) {
                 r.title = "Pasta acima";
                 r.titleColor = theme::kTextMuted;
                 r.icon = Icon::kChevronLeft;
                 return r;
               }
               const Entry& entry = entries_[root ? i : i - 1];
               r.title = entry.name.c_str();
               if (entry.directory) {
                 r.icon = Icon::kFolder;
                 r.chevron = true;
               } else {
                 r.icon = Icon::kFile;
                 formatSize(entry.size, s, n);
                 r.detail = s;
               }
               return r;
             });
}
