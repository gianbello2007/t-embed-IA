#include "apps/FilesApp.h"

#include <strings.h>

#include "ai/AiProvider.h"
#include "apps/ChatApp.h"
#include "apps/EditorApp.h"
#include "apps/ScriptsApp.h"
#include "apps/UsbApp.h"
#include "core/AppManager.h"
#include "hardware/SpiBus.h"
#include "hardware/Storage.h"
#include "ui/FilePicker.h"

namespace {

constexpr uint32_t kMaxTextAttachment = 64UL * 1024UL;
constexpr uint32_t kMaxBinaryAttachment = 4UL * 1024UL * 1024UL;
constexpr uint32_t kJobSliceMs = 25;

struct Location {
  const char* label;
  const char* path;
};
const Location kLocations[] = {
    {"T-EMBED-AI", "/T-EMBED-AI"},
    {"Documentos", "/T-EMBED-AI/DOCUMENTS"},
    {"Projetos", "/T-EMBED-AI/PROJECTS"},
    {"Scripts", "/T-EMBED-AI/SCRIPTS"},
    {"Arquivos", "/T-EMBED-AI/FILES"},
    {"Conversas", "/T-EMBED-AI/CHATS"},
    {"Raiz do cartão", "/"},
};

bool hasExtension(const char* name, const char* const* list) {
  const char* ext = paths::extension(name);
  for (; *list != nullptr; ++list) {
    if (strcasecmp(ext, *list) == 0) return true;
  }
  return false;
}

const char* const kCode[] = {"py", "js", "mjs", "ts", "c", "cpp", "cc", "h", "hpp", "ino", "json",
                             "html", "htm", "xml", "css", "sh", nullptr};
const char* const kText[] = {"txt", "md", "csv", "log", "ini", "yaml", "yml", "toml", "tex", "cfg", nullptr};
const char* const kBinary[] = {"jpg", "jpeg", "png", "gif", "webp", "bmp", "wav", "mp3", "pdf",
                               "bin", "zip", "gz", "elf", "vlw", nullptr};

Icon iconFor(const DirEntry& entry) {
  if (entry.directory) return Icon::kFolder;
  const char* name = entry.name.c_str();
  if (hasExtension(name, kCode)) return Icon::kCode;
  if (hasExtension(name, kText)) return Icon::kEditor;
  const char* ext = paths::extension(name);
  if (strcasecmp(ext, "wav") == 0 || strcasecmp(ext, "mp3") == 0) return Icon::kSpeaker;
  if (strcasecmp(ext, "jsonl") == 0) return Icon::kChat;
  return Icon::kFile;
}

void formatDate(time_t when, char* out, size_t size) {
  if (when < 978307200) {  // before 2001: the card has no real date
    snprintf(out, size, "sem data");
    return;
  }
  struct tm parts;
  localtime_r(&when, &parts);
  strftime(out, size, "%d/%m/%Y %H:%M", &parts);
}

void formatBytes(uint64_t bytes, char* out, size_t size) {
  if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
    snprintf(out, size, "%.1f GB", bytes / (1024.0 * 1024.0 * 1024.0));
  } else {
    FilePicker::formatSize(static_cast<uint32_t>(bytes), out, size);
  }
}

}  // namespace

void FilesApp::begin(FileOps& ops) {
  ops_ = &ops;
  job_.begin(ops);
}

void FilesApp::openAt(const char* directory) {
  start_.assign(directory != nullptr ? directory : "/T-EMBED-AI");
}

const char* FilesApp::title() const {
  if (page_ == Page::kResults) return "Resultados";
  const char* base = paths::base(directory_.c_str());
  snprintf(title_, sizeof(title_), "%s", directory_ == "/" ? "MicroSD" : base);
  return title_;
}

void FilesApp::onEnter() {
  page_ = Page::kBrowse;
  sheet_.close();
  load(start_.c_str());
  start_.assign("/T-EMBED-AI");
}

void FilesApp::onResume() {
  if (page_ == Page::kBrowse && !job_.active()) reload();
  invalidate();
}

void FilesApp::refresh() {
  if (page_ != Page::kBrowse || job_.active() || sheet_.isOpen()) return;
  reload();
  invalidate();
}

void FilesApp::onExit() {
  if (job_.active()) job_.cancel();
  while (job_.active()) job_.step(kJobSliceMs);
  job_.reset();
  jobPending_ = false;
  entries_.clear();
  results_.clear();
}

bool FilesApp::animating() const {
  return job_.active() || sheet_.animating() || list_.animating() || resultsList_.animating();
}

// ------------------------------------------------------------------ listing

void FilesApp::load(const char* directory, const char* select) {
  directory_.assign(directory);
  if (directory_.empty()) directory_.assign("/");
  error_ = !ops_->list(directory_.c_str(), entries_, sort_);
  freeBytes_ = ops_->freeBytes();
  const uint16_t extra = directory_ == "/" ? 0 : 1;
  uint16_t selected = 0;
  if (select != nullptr) {
    for (size_t i = 0; i < entries_.size(); ++i) {
      if (entries_[i].name == select) {
        selected = static_cast<uint16_t>(i + extra);
        break;
      }
    }
  }
  list_.reset(static_cast<uint16_t>(entries_.size() + extra), selected);
  invalidate();
}

void FilesApp::reload() {
  const DirEntry* entry = selectedEntry();
  const PString keep = entry != nullptr ? entry->name : PString();
  load(directory_.c_str(), keep.empty() ? nullptr : keep.c_str());
}

void FilesApp::goUp() {
  const PString child(paths::base(directory_.c_str()));
  const PString parent = paths::parent(directory_.c_str());
  load(parent.c_str(), child.c_str());
}

const DirEntry* FilesApp::selectedEntry() const {
  const uint16_t extra = directory_ == "/" ? 0 : 1;
  const uint16_t index = list_.selected();
  if (index < extra || static_cast<size_t>(index - extra) >= entries_.size()) return nullptr;
  return &entries_[index - extra];
}

PString FilesApp::selectedPath() const {
  const DirEntry* entry = selectedEntry();
  return entry != nullptr ? paths::join(directory_.c_str(), entry->name.c_str()) : PString();
}

// ------------------------------------------------------------------ actions

void FilesApp::openEntrySheet() {
  const DirEntry* entry = selectedEntry();
  const PString path = selectedPath();
  sheet_.open(entry != nullptr ? entry->name.c_str() : (directory_ == "/" ? "MicroSD" : directory_.c_str()));
  if (entry != nullptr) {
    const bool locked = ops_->isProtected(path.c_str());
    if (entry->directory) {
      sheet_.add(kOpenFolder, Icon::kFolder, "Abrir");
    } else {
      ScriptRunner::Lang lang;
      if (services_->scriptsApp != nullptr && ScriptRunner::langForPath(entry->name.c_str(), lang)) {
        sheet_.add(kRunScript, Icon::kPlay, "Executar", ScriptRunner::engineName(lang), theme::kAccent);
      }
      if (!hasExtension(entry->name.c_str(), kBinary)) sheet_.add(kOpenEditor, Icon::kEditor, "Abrir no editor");
      if (mimeForPath(entry->name.c_str()) != nullptr) sheet_.add(kAttach, Icon::kAttach, "Enviar ao chat");
      if (services_->usbApp != nullptr) {
        if (!hasExtension(entry->name.c_str(), kBinary) && entry->size <= UsbApp::kMaxTypeBytes) {
          sheet_.add(kTypeUsb, Icon::kKeyboard, "Digitar no computador", "teclado USB");
        }
        sheet_.add(kSendUsb, Icon::kUpload, "Enviar ao computador", "USB + receptor");
      }
    }
    if (!locked) sheet_.add(kRename, Icon::kPencil, "Renomear");
    sheet_.add(kCopy, Icon::kCopy, "Copiar");
    if (!locked) sheet_.add(kCut, Icon::kScissors, "Recortar (mover)");
    if (!entry->directory) sheet_.add(kDuplicate, Icon::kCopy, "Duplicar");
    if (!locked) sheet_.add(kDelete, Icon::kTrash, "Apagar", nullptr, theme::kError);
    sheet_.add(kProperties, Icon::kInfo, "Propriedades");
  }
  if (!clip_.path.empty()) {
    sheet_.add(kPaste, Icon::kCheck, clip_.cut ? "Mover para cá" : "Colar aqui",
               paths::base(clip_.path.c_str()), theme::kAccent);
  }
  sheet_.add(kNewFolder, Icon::kFolder, "Nova pasta");
  sheet_.add(kNewFile, Icon::kFile, "Novo arquivo");
  sheet_.add(kSearch, Icon::kSearch, "Buscar nesta pasta");
  sheet_.add(kGoto, Icon::kChevronRight, "Ir para…");
  sheet_.add(kSort, Icon::kSliders, "Ordenar",
             sort_ == SortMode::kName ? "nome" : (sort_ == SortMode::kSize ? "tamanho" : "data"));
  sheet_.add(kSpace, Icon::kSd, "Espaço do cartão");
  invalidate();
}

void FilesApp::askName(const char* prompt, const char* initial, int action) {
  Keyboard::Options options;
  options.prompt = prompt;
  options.initial = initial;
  options.maxBytes = 96;
  keyboard_.open(options, [this, action](bool accepted, const String& text) {
    if (!accepted) return;
    if (!paths::validName(text.c_str())) {
      services_->apps->toast("Nome inválido", theme::kError);
      return;
    }
    const PString target = paths::join(directory_.c_str(), text.c_str());
    if (ops_->exists(target.c_str())) {
      services_->apps->toast("Já existe um item com esse nome", theme::kWarning);
      return;
    }
    bool ok = false;
    if (action == kRename) {
      ok = ops_->rename(selectedPath().c_str(), target.c_str());
    } else if (action == kNewFolder) {
      ok = ops_->makeDirectory(target.c_str());
    } else if (action == kNewFile) {
      ok = ops_->createFile(target.c_str(), "");
      if (ok) {
        load(directory_.c_str(), text.c_str());
        openEditor(target);
        return;
      }
    }
    services_->apps->toast(ok ? "Pronto" : "Não foi possível concluir", ok ? theme::kGood : theme::kError);
    load(directory_.c_str(), text.c_str());
  });
  services_->apps->push(&keyboard_);
}

void FilesApp::startJob(const char* title) {
  snprintf(jobTitle_, sizeof(jobTitle_), "%s", title);
  jobPending_ = true;
  invalidate();
}

void FilesApp::openEditor(const PString& path) {
  if (services_->editorApp == nullptr) return;
  services_->editorApp->openFile(path.c_str());
  services_->apps->push(services_->editorApp);
}

void FilesApp::attachToChat(const PString& path, uint32_t size) {
  const char* mime = mimeForPath(path.c_str());
  if (mime == nullptr || services_->chatApp == nullptr) return;
  const bool text = strncmp(mime, "text/", 5) == 0;
  if (size == 0 || size > (text ? kMaxTextAttachment : kMaxBinaryAttachment)) {
    services_->apps->toast(text ? "Texto acima de 64 KB" : "Arquivo acima de 4 MB", theme::kError);
    return;
  }
  services_->chatApp->startWithAttachment(path, size, mime, "");
  services_->apps->push(services_->chatApp);
}

void FilesApp::showProperties(const DirEntry& entry, const PString& path) {
  char detail[28];
  sheet_.open(entry.name.c_str());
  if (entry.directory) {
    snprintf(detail, sizeof(detail), "%u arq., %u pastas", static_cast<unsigned>(job_.filesTotal()),
             static_cast<unsigned>(job_.foldersTotal() > 0 ? job_.foldersTotal() - 1 : 0));
    sheet_.add(kNone, Icon::kFolder, "Conteúdo", detail);
    formatBytes(job_.bytesTotal(), detail, sizeof(detail));
    sheet_.add(kNone, Icon::kSd, "Tamanho total", detail);
  } else {
    const char* ext = paths::extension(entry.name.c_str());
    snprintf(detail, sizeof(detail), "%s", ext[0] != '\0' ? ext : "sem extensão");
    sheet_.add(kNone, iconFor(entry), "Tipo", detail);
    formatBytes(entry.size, detail, sizeof(detail));
    sheet_.add(kNone, Icon::kSd, "Tamanho", detail);
  }
  formatDate(entry.modified, detail, sizeof(detail));
  sheet_.add(kNone, Icon::kClock, "Modificado", detail);
  const PString parent = paths::parent(path.c_str());
  sheet_.add(kNone, Icon::kFolder, "Local", paths::base(parent.c_str())[0] != '\0'
                                                      ? paths::base(parent.c_str())
                                                      : "/");
  if (ops_->isProtected(path.c_str())) sheet_.add(kNone, Icon::kInfo, "Pasta do sistema", "protegida");
  invalidate();
}

void FilesApp::runAction(int action) {
  const DirEntry* entry = selectedEntry();
  const PString path = selectedPath();
  if (action >= kLocation && action < kLocation + static_cast<int>(sizeof(kLocations) / sizeof(kLocations[0]))) {
    load(kLocations[action - kLocation].path);
    return;
  }
  switch (action) {
    case kOpenFolder:
      if (entry != nullptr) load(path.c_str());
      break;
    case kOpenEditor:
      if (entry != nullptr) openEditor(path);
      break;
    case kAttach:
      if (entry != nullptr) attachToChat(path, entry->size);
      break;
    case kTypeUsb:
      if (entry != nullptr && !entry->directory) services_->usbApp->typeFile(path.c_str());
      break;
    case kSendUsb:
      if (entry != nullptr && !entry->directory) services_->usbApp->sendFile(path.c_str());
      break;
    case kRunScript:
      if (entry != nullptr && !entry->directory) services_->scriptsApp->runFile(path.c_str());
      break;
    case kRename:
      if (entry != nullptr) askName("Novo nome", entry->name.c_str(), kRename);
      break;
    case kCopy:
    case kCut:
      if (entry != nullptr) {
        clip_.path = path;
        clip_.cut = action == kCut;
        services_->apps->toast("Abra a pasta de destino e use Colar aqui", theme::kAccent, 2600);
      }
      break;
    case kDuplicate:
      if (entry != nullptr && job_.startCopy(path.c_str(), directory_.c_str())) {
        startJob("Duplicando");
      } else if (entry != nullptr) {
        services_->apps->toast(job_.error(), theme::kError);
      }
      break;
    case kDelete:
      if (entry != nullptr) {
        char heading[48];
        snprintf(heading, sizeof(heading), "Apagar \"%s\"?", entry->name.c_str());
        sheet_.open(heading);
        sheet_.add(kConfirmDelete, Icon::kTrash, entry->directory ? "Apagar pasta e conteúdo" : "Apagar",
                   nullptr, theme::kError);
        sheet_.add(kNone, Icon::kCross, "Cancelar");
      }
      break;
    case kConfirmDelete:
      if (entry != nullptr) {
        if (clip_.path == path) clip_.path.clear();
        if (job_.startDelete(path.c_str())) {
          startJob("Apagando");
        } else {
          services_->apps->toast(job_.error(), theme::kError);
        }
      }
      break;
    case kProperties:
      if (entry == nullptr) break;
      if (entry->directory) {
        jobSubject_ = path;
        if (job_.startMeasure(path.c_str())) startJob("Calculando tamanho");
      } else {
        showProperties(*entry, path);
      }
      break;
    case kPaste: {
      if (clip_.path.empty()) break;
      const bool cut = clip_.cut;
      const bool started = cut ? job_.startMove(clip_.path.c_str(), directory_.c_str())
                               : job_.startCopy(clip_.path.c_str(), directory_.c_str());
      if (!started) {
        services_->apps->toast(job_.error(), theme::kError);
        break;
      }
      if (cut) clip_.path.clear();
      startJob(cut ? "Movendo" : "Copiando");
      break;
    }
    case kNewFolder:
      askName("Nome da pasta", "Nova pasta", kNewFolder);
      break;
    case kNewFile:
      askName("Nome do arquivo", "novo.txt", kNewFile);
      break;
    case kSearch: {
      Keyboard::Options options;
      options.prompt = "Buscar nomes";
      options.initial = String(query_.c_str());
      options.maxBytes = 60;
      keyboard_.open(options, [this](bool accepted, const String& text) {
        if (!accepted || text.length() == 0) return;
        query_.assign(text.c_str());
        if (job_.startSearch(directory_.c_str(), query_.c_str())) startJob("Buscando");
      });
      services_->apps->push(&keyboard_);
      break;
    }
    case kGoto:
      sheet_.open("Ir para");
      for (size_t i = 0; i < sizeof(kLocations) / sizeof(kLocations[0]); ++i) {
        sheet_.add(kLocation + static_cast<int>(i), Icon::kFolder, kLocations[i].label);
      }
      break;
    case kSort:
      sort_ = sort_ == SortMode::kName ? SortMode::kSize : (sort_ == SortMode::kSize ? SortMode::kDate : SortMode::kName);
      reload();
      services_->apps->toast(sort_ == SortMode::kName ? "Ordem: nome"
                             : sort_ == SortMode::kSize ? "Ordem: tamanho"
                                                        : "Ordem: data");
      break;
    case kSpace: {
      char detail[28];
      services_->spi->lock();
      const uint64_t total = services_->storage->totalBytes();
      const uint64_t used = services_->storage->usedBytes();
      services_->spi->unlock();
      sheet_.open("MicroSD");
      formatBytes(total, detail, sizeof(detail));
      sheet_.add(kNone, Icon::kSd, "Capacidade", detail);
      formatBytes(used, detail, sizeof(detail));
      sheet_.add(kNone, Icon::kSd, "Em uso", detail);
      formatBytes(total > used ? total - used : 0, detail, sizeof(detail));
      sheet_.add(kNone, Icon::kSd, "Livre", detail);
      break;
    }
    case kRemount: {
      services_->spi->lock();
      const bool ok = services_->storage->remount();
      services_->spi->unlock();
      services_->apps->toast(ok ? "MicroSD montado" : "MicroSD não encontrado", ok ? theme::kGood : theme::kError);
      load("/T-EMBED-AI");
      break;
    }
    default:
      break;
  }
  invalidate();
}

void FilesApp::finishJob() {
  jobPending_ = false;
  const FileJob::Phase phase = job_.phase();
  const FileJob::Kind kind = job_.kind();
  if (phase == FileJob::Phase::kFailed || phase == FileJob::Phase::kCancelled) {
    services_->apps->toast(job_.error(), phase == FileJob::Phase::kFailed ? theme::kError : theme::kWarning);
    reload();
    job_.reset();
    return;
  }
  switch (kind) {
    case FileJob::Kind::kSearch:
      results_ = job_.results();
      if (results_.empty()) {
        services_->apps->toast("Nada encontrado", theme::kWarning);
      } else {
        page_ = Page::kResults;
        resultsList_.reset(static_cast<uint16_t>(results_.size()));
      }
      break;
    case FileJob::Kind::kMeasure: {
      DirEntry entry;
      if (ops_->stat(jobSubject_.c_str(), entry)) showProperties(entry, jobSubject_);
      break;
    }
    case FileJob::Kind::kCopy:
    case FileJob::Kind::kMove: {
      const PString name(paths::base(job_.target().c_str()));
      load(directory_.c_str(), name.c_str());
      services_->apps->toast(kind == FileJob::Kind::kCopy ? "Copiado" : "Movido", theme::kGood);
      break;
    }
    case FileJob::Kind::kDelete:
      reload();
      services_->apps->toast("Apagado", theme::kGood);
      break;
    default:
      break;
  }
  if (kind != FileJob::Kind::kMeasure) job_.reset();
  invalidate();
}

void FilesApp::tick() {
  if (!jobPending_) return;
  if (job_.active()) job_.step(kJobSliceMs);
  if (!job_.active()) finishJob();
  invalidate();
}

// ------------------------------------------------------------------ input

bool FilesApp::handleBrowse(const InputEvent& event) {
  if (!ops_->available()) {
    if (event.type == InputEventType::kPrimaryClick) {
      runAction(kRemount);
      return true;
    }
    return false;
  }
  if (list_.handle(event)) {
    invalidate();
    return true;
  }
  const bool root = directory_ == "/";
  switch (event.type) {
    case InputEventType::kPrimaryClick: {
      if (!root && list_.selected() == 0) {
        goUp();
        return true;
      }
      const DirEntry* entry = selectedEntry();
      if (entry == nullptr) {
        openEntrySheet();
      } else if (entry->directory) {
        load(selectedPath().c_str());
      } else {
        openEntrySheet();
      }
      return true;
    }
    case InputEventType::kPrimaryLongPress:
      openEntrySheet();
      return true;
    case InputEventType::kBackClick:
      if (root) return false;
      goUp();
      return true;
    default:
      return false;
  }
}

bool FilesApp::handleResults(const InputEvent& event) {
  if (resultsList_.handle(event)) {
    invalidate();
    return true;
  }
  if (event.type == InputEventType::kBackClick) {
    page_ = Page::kBrowse;
    reload();
    return true;
  }
  if (event.type == InputEventType::kPrimaryClick && resultsList_.selected() < results_.size()) {
    const PString path = results_[resultsList_.selected()];
    const PString parent = paths::parent(path.c_str());
    page_ = Page::kBrowse;
    load(parent.c_str(), paths::base(path.c_str()));
    return true;
  }
  return event.type != InputEventType::kBackLongPress;
}

bool FilesApp::handle(const InputEvent& event) {
  if (jobPending_) {
    if (event.type == InputEventType::kBackClick || event.type == InputEventType::kBackLongPress) {
      job_.cancel();
    }
    return true;
  }
  if (sheet_.isOpen()) {
    const int result = sheet_.handle(event);
    if (result >= 0) runAction(result);
    invalidate();
    return true;
  }
  return page_ == Page::kResults ? handleResults(event) : handleBrowse(event);
}

// ------------------------------------------------------------------ drawing

void FilesApp::drawBrowse(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  if (!ops_->available()) {
    mascot_.setMood(Mascot::Mood::kSleeping);
    mascot_.scene(gfx, "Sem cartão MicroSD", "Insira o cartão para ver seus arquivos");
    gfx.hint("clique: tentar de novo · botão: voltar");
    return;
  }
  char space[32];
  char amount[20];
  formatBytes(freeBytes_, amount, sizeof(amount));
  snprintf(space, sizeof(space), "%s livres", amount);
  const int16_t spaceWidth = gfx.textWidth(space, Font::kSmall);
  gfx.text(space, theme::kWidth - theme::kPadding, theme::kContentTop + 2, Font::kSmall,
           theme::kTextFaint, TR_DATUM);
  // The folder; a "copied" mark while the clipboard holds a file.
  const bool holding = !clip_.path.empty();
  gfx.icon(holding ? Icon::kCopy : Icon::kFolder, theme::kPadding + 6, theme::kContentTop + 9, 12,
           holding ? theme::kAccent : theme::kTextFaint);
  gfx.textFit(directory_.c_str(), theme::kPadding + 18, theme::kContentTop + 2,
              theme::kWidth - 2 * theme::kPadding - spaceWidth - 26, Font::kSmall, theme::kTextMuted);
  const bool root = directory_ == "/";
  if (error_) {
    gfx.text("Pasta indisponível", theme::kWidth / 2, 90, Font::kBody, theme::kWarning, TC_DATUM);
    return;
  }
  if (entries_.empty() && root) {
    mascot_.setMood(Mascot::Mood::kIdle);
    mascot_.scene(gfx, "Cartão vazio", "Crie uma pasta ou um arquivo para começar");
    gfx.hint("segure: criar · botão: voltar");
    return;
  }
  list_.draw(gfx, theme::kContentTop + 18, theme::kContentHeight - 18,
             [this, root](uint16_t i, char* s, size_t n) {
               ListRow r;
               r.hasIcon = true;
               if (!root && i == 0) {
                 r.title = "Pasta acima";
                 r.titleColor = theme::kTextMuted;
                 r.icon = Icon::kChevronLeft;
                 r.detail = entries_.empty() ? "pasta vazia" : nullptr;
                 return r;
               }
               const DirEntry& entry = entries_[root ? i : i - 1];
               r.title = entry.name.c_str();
               r.icon = iconFor(entry);
               if (entry.directory) {
                 r.chevron = true;
               } else {
                 FilePicker::formatSize(entry.size, s, n);
                 r.detail = s;
               }
               if (!clip_.path.empty() && paths::parent(clip_.path.c_str()) == directory_ &&
                   entry.name == paths::base(clip_.path.c_str())) {
                 r.titleColor = theme::kAccent;
               }
               return r;
             });
}

void FilesApp::drawResults(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  char header[64];
  snprintf(header, sizeof(header), "\"%s\" · %u resultado(s)%s", query_.c_str(),
           static_cast<unsigned>(results_.size()),
           results_.size() >= FileJob::kMaxResults ? " (limite)" : "");
  gfx.textFit(header, theme::kPadding, theme::kContentTop + 2, theme::kWidth - 2 * theme::kPadding,
              Font::kSmall, theme::kTextMuted);
  resultsList_.draw(gfx, theme::kContentTop + 18, theme::kContentHeight - 18,
                    [this](uint16_t i, char* s, size_t n) {
                      ListRow r;
                      r.hasIcon = true;
                      const PString& path = results_[i];
                      r.title = paths::base(path.c_str());
                      r.icon = Icon::kFile;
                      const PString parent = paths::parent(path.c_str());
                      snprintf(s, n, "%s", parent == "/" ? "/" : paths::base(parent.c_str()));
                      r.detail = s;
                      return r;
                    });
}

void FilesApp::draw(Gfx& gfx) {
  if (page_ == Page::kResults) {
    drawResults(gfx);
  } else {
    drawBrowse(gfx);
  }
  if (jobPending_) {
    char line1[48];
    char line2[48];
    if (job_.phase() == FileJob::Phase::kPlanning) {
      snprintf(line1, sizeof(line1), "Analisando… %u itens", static_cast<unsigned>(job_.itemsTotal()));
    } else {
      snprintf(line1, sizeof(line1), "%u de %u itens", static_cast<unsigned>(job_.itemsDone()),
               static_cast<unsigned>(job_.itemsTotal()));
    }
    snprintf(line2, sizeof(line2), "botão: cancelar");
    overlay::card(gfx, jobTitle_, line1, line2, job_.progress());
  }
  sheet_.draw(gfx);
}
