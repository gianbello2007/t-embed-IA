#include "apps/HardwareLabApp.h"

#include "core/AppManager.h"
#include "hardware/SdBench.h"
#include "hardware/SpiBus.h"
#include "hardware/Storage.h"
#include "services/FileOps.h"

namespace {
enum SdRow : uint8_t { kState, kType, kSize, kSpace, kFolders, kSpeed, kCreate, kRemount, kSdRows };
}  // namespace

void LabSdScreen::onEnter() {
  list_.reset(kSdRows);
  refresh();
}

void LabSdScreen::onExit() {
  services_->sdBench->cancel();
}

void LabSdScreen::refresh() {
  Storage& storage = *services_->storage;
  SpiBus& bus = *services_->spi;
  bus.lock();
  type_ = storage.cardTypeLabel();
  cardBytes_ = storage.cardBytes();
  total_ = storage.totalBytes();
  used_ = storage.usedBytes();
  bus.unlock();
  checkFolders(false);
}

void LabSdScreen::checkFolders(bool create) {
  FileOps& files = *services_->files;
  foldersTotal_ = static_cast<uint8_t>(Storage::systemFolderCount());
  foldersOk_ = 0;
  if (!files.available()) return;
  for (size_t i = 0; i < Storage::systemFolderCount(); ++i) {
    const char* path = Storage::systemFolder(i);
    bool ok = files.exists(path);
    if (!ok && create) ok = files.makeDirectory(path);
    if (ok) ++foldersOk_;
  }
}

bool LabSdScreen::handle(const InputEvent& event) {
  SdBench& bench = *services_->sdBench;
  if (bench.active()) {
    if (event.type == InputEventType::kPrimaryClick || event.type == InputEventType::kBackClick) bench.cancel();
    return true;  // nothing else while the test runs
  }
  if (list_.handle(event)) return true;
  if (event.type != InputEventType::kPrimaryClick) return false;
  switch (list_.selected()) {
    case kSpeed:
      if (!bench.start()) services_->apps->toast(bench.error(), theme::kError);
      break;
    case kCreate: {
      checkFolders(true);
      char text[48];
      snprintf(text, sizeof(text), "Pastas do sistema: %u de %u", foldersOk_, foldersTotal_);
      services_->apps->toast(text, foldersOk_ == foldersTotal_ ? theme::kGood : theme::kWarning);
      break;
    }
    case kRemount: {
      SpiBus& bus = *services_->spi;
      bus.lock();
      const bool ok = services_->storage->remount();
      bus.unlock();
      services_->apps->toast(ok ? "MicroSD montado" : services_->storage->lastError(), ok ? theme::kGood : theme::kError);
      refresh();
      break;
    }
    default:
      refresh();
      break;
  }
  return true;
}

void LabSdScreen::tick() {
  SdBench& bench = *services_->sdBench;
  if (!bench.active()) return;
  bench.step();
  if (!bench.active()) {
    refresh();
    if (bench.phase() == SdBench::Phase::kDone) {
      services_->apps->toast("Teste concluído: dados conferem", theme::kGood);
    } else {
      services_->apps->toast(bench.error(), theme::kError);
    }
  }
}

bool LabSdScreen::animating() const {
  return services_->sdBench->active() || list_.animating();
}

void LabSdScreen::draw(Gfx& gfx) {
  Storage& storage = *services_->storage;
  SdBench& bench = *services_->sdBench;
  list_.draw(gfx, theme::kContentTop + 2, theme::kContentHeight - 2, [&](uint16_t i, char* s, size_t n) {
    ListRow r;
    s[0] = '\0';
    switch (i) {
      case kState:
        r.title = "Estado";
        snprintf(s, n, "%s", storage.isMounted() ? "montado (FAT)" : storage.lastError());
        r.detailColor = storage.isMounted() ? theme::kGood : theme::kError;
        break;
      case kType:
        r.title = "Tipo de cartão";
        snprintf(s, n, "%s", type_);
        break;
      case kSize:
        r.title = "Tamanho do cartão";
        if (cardBytes_ > 0) snprintf(s, n, "%.2f GB", cardBytes_ / 1e9);
        break;
      case kSpace:
        r.title = "Espaço usado";
        if (total_ > 0) snprintf(s, n, "%.1f de %.1f GB", used_ / 1e9, total_ / 1e9);
        break;
      case kFolders:
        r.title = "Pastas do sistema";
        snprintf(s, n, "%u de %u", foldersOk_, foldersTotal_);
        r.detailColor = foldersOk_ == foldersTotal_ ? theme::kGood : theme::kWarning;
        break;
      case kSpeed:
        r.title = "Testar gravação e leitura";
        r.hasIcon = true;
        r.icon = Icon::kPlay;
        if (bench.phase() == SdBench::Phase::kDone) {
          snprintf(s, n, "%lu / %lu KB/s", static_cast<unsigned long>(bench.writeKBps()),
                   static_cast<unsigned long>(bench.readKBps()));
          r.detailColor = theme::kGood;
        } else if (bench.phase() == SdBench::Phase::kFailed) {
          snprintf(s, n, "falhou");
          r.detailColor = theme::kError;
        } else {
          snprintf(s, n, "512 KB");
        }
        break;
      case kCreate:
        r.title = "Criar pastas que faltam";
        r.hasIcon = true;
        r.icon = Icon::kFolder;
        break;
      case kRemount:
        r.title = "Remontar o cartão";
        r.hasIcon = true;
        r.icon = Icon::kSd;
        break;
    }
    r.detail = s[0] != '\0' ? s : nullptr;
    return r;
  });
  if (bench.active()) {
    overlay::card(gfx, "Testando o MicroSD",
                  bench.phase() == SdBench::Phase::kWriting ? "gravando 512 KB em TEMP…" : "lendo e conferindo…",
                  "apertar: cancelar", bench.progress());
  }
}
