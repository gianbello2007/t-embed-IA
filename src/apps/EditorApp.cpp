#include "apps/EditorApp.h"

#include <SD.h>
#include <esp_task_wdt.h>

#include "ai/AiService.h"
#include "apps/ChatApp.h"
#include "apps/ScriptsApp.h"
#include "apps/UsbApp.h"
#include "core/AppManager.h"
#include "core/Clipboard.h"
#include "hardware/Rgb.h"
#include "hardware/SpiBus.h"
#include "services/FileOps.h"
#include "ui/CodeStyle.h"

namespace {

constexpr int16_t kHeaderHeight = 18;
constexpr int16_t kAreaTop = theme::kContentTop + kHeaderHeight;
constexpr int16_t kAreaHeight = theme::kHeight - kAreaTop;
constexpr int16_t kMaxCursorRows = 5;
constexpr uint32_t kAiMaxBytes = 64UL * 1024UL;
constexpr size_t kLineEditMax = 4000;
constexpr const char* kRecentFile = "/T-EMBED-AI/CONFIG/recent.txt";

constexpr const char* kEditorSystem =
    "Você é um assistente de programação dentro de um editor de texto embarcado (T-Embed AI). "
    "Você recebe um arquivo e um pedido de alteração. Responda com o ARQUIVO COMPLETO já "
    "alterado dentro de um único bloco de código cercado por crases, com a cerca mais longa do "
    "que qualquer sequência de crases dentro do arquivo (a mesma cerca usada no pedido). Não omita nem resuma partes do arquivo e não use "
    "reticências no lugar de código. Depois do bloco, explique as mudanças em no máximo três "
    "linhas curtas, em português do Brasil.";


using codestyle::advanceColumns;
using codestyle::expandTabs;
inline uint16_t colorFor(syntax::Kind kind) { return codestyle::color(kind); }

class SdTextSink : public TextSink {
 public:
  explicit SdTextSink(SpiBus* bus) : bus_(bus) {}
  ~SdTextSink() override {
    if (buffer_ != nullptr) heap_caps_free(buffer_);
  }
  bool open(const char* path) {
    buffer_ = static_cast<char*>(psramAlloc(kSize));
    if (buffer_ == nullptr) return false;
    bus_->lock();
    file_ = SD.open(path, FILE_WRITE);
    bus_->unlock();
    return static_cast<bool>(file_);
  }
  bool write(const char* data, size_t length) override {
    while (length > 0) {
      const size_t n = std::min(length, kSize - used_);
      memcpy(buffer_ + used_, data, n);
      used_ += n;
      data += n;
      length -= n;
      if (used_ == kSize && !flush()) return false;
    }
    return true;
  }
  bool close() {
    const bool ok = flush();
    bus_->lock();
    file_.close();
    bus_->unlock();
    return ok;
  }

 private:
  bool flush() {
    if (used_ == 0) return true;
    bus_->lock();
    const size_t written = file_.write(reinterpret_cast<const uint8_t*>(buffer_), used_);
    bus_->unlock();
    // Saving an 8 MB file runs inside one loop pass: keep the loop watchdog
    // (HealthMonitor) fed.
    esp_task_wdt_reset();
    const bool ok = written == used_;
    used_ = 0;
    return ok;
  }

  static constexpr size_t kSize = 4096;
  SpiBus* bus_;
  File file_;
  char* buffer_{nullptr};
  size_t used_{0};
};

}  // namespace

// ------------------------------------------------------------------ source

bool SdTextSource::open(const char* path) {
  close();
  bus_->lock();
  file_ = SD.open(path, FILE_READ);
  open_ = file_ && !file_.isDirectory();
  size_ = open_ ? static_cast<uint32_t>(file_.size()) : 0;
  if (!open_ && file_) file_.close();
  bus_->unlock();
  return open_;
}

void SdTextSource::close() {
  if (!open_) return;
  bus_->lock();
  file_.close();
  bus_->unlock();
  open_ = false;
  size_ = 0;
}

size_t SdTextSource::read(uint32_t offset, char* out, size_t length) {
  if (!open_) return 0;
  bus_->lock();
  size_t got = 0;
  if (file_.seek(offset)) got = file_.read(reinterpret_cast<uint8_t*>(out), length);
  bus_->unlock();
  return got;
}

// ------------------------------------------------------------------ app

void EditorApp::begin(AiService& ai) {
  ai_ = &ai;
}

void EditorApp::openFile(const char* path, uint32_t line, const char* aiRequest) {
  pendingPath_.assign(path);
  pendingLine_ = line;
  pendingAi_.assign(aiRequest != nullptr ? aiRequest : "");
  openedWithFile_ = true;
}

void EditorApp::openStart() {
  pendingPath_.clear();
  pendingLine_ = 0;
  pendingAi_.clear();
  openedWithFile_ = false;
}

void EditorApp::returnFromScript(uint32_t line, const char* aiRequest) {
  if (mode_ != Mode::kEdit) return;
  jumpAndAsk(line, PString(aiRequest != nullptr ? aiRequest : ""));
}

void EditorApp::jumpAndAsk(uint32_t line, const PString& request) {
  if (line > 0 && buffer_.lineCount() > 0) {
    cursor_ = std::min<size_t>(line - 1, buffer_.lineCount() - 1);
    ensureVisible();
  }
  if (request.empty()) return;
  if (ai_->busy()) {
    toast("A IA está ocupada com outro pedido", theme::kWarning);
    return;
  }
  if (buffer_.byteSize() > kAiMaxBytes) {
    toast("Arquivo acima de 64 KB: grande demais para a IA", theme::kWarning);
    return;
  }
  aiInstruction_ = request;
  startAi(aiInstruction_);
}

const char* EditorApp::title() const {
  if (mode_ == Mode::kStart || path_.empty()) return "Editor";
  snprintf(title_, sizeof(title_), "%s%s", paths::base(path_.c_str()),
           buffer_.modified() ? " •" : "");
  return title_;
}

void EditorApp::toast(const char* text, uint16_t color) {
  services_->apps->toast(text, color);
}

void EditorApp::onEnter() {
  source_.setBus(services_->spi);
  sheet_.close();
  if (!pendingPath_.empty()) {
    const PString path = pendingPath_;
    pendingPath_.clear();
    loadLine_ = pendingLine_;
    loadAi_ = pendingAi_;
    pendingLine_ = 0;
    pendingAi_.clear();
    beginLoad(path.c_str());
    return;
  }
  openedWithFile_ = false;  // launched from the home screen
  showStart();
}

void EditorApp::onExit() {
  if (mode_ == Mode::kAiWaiting) ai_->cancel();
  source_.close();
  buffer_.reset();
  path_.clear();
  current_.clear();
  proposed_.clear();
  review_.clear();
  aiChat_.clear();
  mode_ = Mode::kStart;
}

void EditorApp::onResume() {
  if (mode_ == Mode::kStart) loadRecents();
  invalidate();
}

bool EditorApp::animating() const {
  return mode_ == Mode::kLoading || mode_ == Mode::kAiWaiting || sheet_.animating() ||
         (mode_ == Mode::kStart && startList_.animating());
}

// ------------------------------------------------------------------ start page

void EditorApp::showStart() {
  source_.close();
  buffer_.reset();
  path_.clear();
  mode_ = Mode::kStart;
  loadRecents();
  startList_.reset(static_cast<uint16_t>(5 + recents_.size()));
  invalidate();
}

void EditorApp::loadRecents() {
  recents_.clear();
  PString text;
  if (services_->files == nullptr || !services_->files->readText(kRecentFile, text, 4096)) return;
  PVector<PString> lines;
  TextBuffer::splitLines(text.data(), text.size(), lines);
  for (PString& line : lines) {
    if (!line.empty() && recents_.size() < 8) recents_.push_back(std::move(line));
  }
}

void EditorApp::rememberRecent(const char* path) {
  if (services_->files == nullptr || !services_->files->available()) return;
  loadRecents();
  PVector<PString> updated;
  updated.emplace_back(path);
  for (const PString& entry : recents_) {
    if (entry != path && updated.size() < 8) updated.push_back(entry);
  }
  recents_ = updated;
  PString text;
  for (const PString& entry : recents_) {
    text += entry;
    text += '\n';
  }
  services_->files->writeText(kRecentFile, text.data(), text.size());
}

void EditorApp::startNew(const char* suggested, const char* folder, const char* content) {
  if (services_->files == nullptr || !services_->files->available()) {
    toast("Insira um MicroSD", theme::kWarning);
    return;
  }
  Keyboard::Options options;
  options.prompt = "Nome do arquivo";
  options.initial = suggested;
  options.maxBytes = 96;
  const PString dir(folder);
  const PString body(content);
  keyboard_.open(options, [this, dir, body](bool accepted, const String& text) {
    if (!accepted) return;
    if (!paths::validName(text.c_str())) {
      toast("Nome inválido", theme::kError);
      return;
    }
    const PString path = services_->files->uniqueName(dir.c_str(), text.c_str());
    if (!services_->files->createFile(path.c_str(), body.c_str())) {
      toast("Não foi possível criar o arquivo", theme::kError);
      return;
    }
    beginLoad(path.c_str());
  });
  services_->apps->push(&keyboard_);
}

void EditorApp::chooseFile() {
  if (services_->files == nullptr || !services_->files->available()) {
    toast("Insira um MicroSD", theme::kWarning);
    return;
  }
  picker_.open("Abrir arquivo", "/T-EMBED-AI", nullptr,
               [this](const PString& path, uint32_t) { beginLoad(path.c_str()); });
  services_->apps->push(&picker_);
}

bool EditorApp::handleStart(const InputEvent& event) {
  if (startList_.handle(event)) {
    invalidate();
    return true;
  }
  if (event.type != InputEventType::kPrimaryClick) return false;
  const uint16_t row = startList_.selected();
  switch (row) {
    case 0:
      startNew("documento.md", "/T-EMBED-AI/DOCUMENTS", "# Novo documento\n\n");
      break;
    case 1:
      startNew("script.py", "/T-EMBED-AI/SCRIPTS/PYTHON",
               "# Script Python criado no T-Embed AI\n\nprint(\"Olá do T-Embed AI\")\n");
      break;
    case 2:
      startNew("script.js", "/T-EMBED-AI/SCRIPTS/JAVASCRIPT",
               "// Script JavaScript criado no T-Embed AI\n\nconsole.log(\"Olá do T-Embed AI\");\n");
      break;
    case 3:
      startNew("notas.txt", "/T-EMBED-AI/DOCUMENTS", "");
      break;
    case 4:
      chooseFile();
      break;
    default:
      if (static_cast<size_t>(row - 5) < recents_.size()) beginLoad(recents_[row - 5].c_str());
      break;
  }
  return true;
}

void EditorApp::drawStart(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  if (services_->files == nullptr || !services_->files->available()) {
    mascot_.setMood(Mascot::Mood::kSleeping);
    mascot_.scene(gfx, "Sem cartão MicroSD", "O editor abre e salva arquivos no cartão");
    gfx.hint("botão: voltar");
    return;
  }
  startList_.draw(gfx, theme::kContentTop + 4, theme::kContentHeight - 4,
                  [this](uint16_t i, char* s, size_t n) {
                    ListRow r;
                    r.hasIcon = true;
                    switch (i) {
                      case 0:
                        r.title = "Novo documento";
                        r.icon = Icon::kEditor;
                        r.detail = ".md";
                        break;
                      case 1:
                        r.title = "Novo script Python";
                        r.icon = Icon::kCode;
                        r.detail = ".py";
                        break;
                      case 2:
                        r.title = "Novo script JavaScript";
                        r.icon = Icon::kCode;
                        r.detail = ".js";
                        break;
                      case 3:
                        r.title = "Novo arquivo de texto";
                        r.icon = Icon::kFile;
                        r.detail = ".txt";
                        break;
                      case 4:
                        r.title = "Abrir arquivo…";
                        r.icon = Icon::kFolder;
                        r.chevron = true;
                        break;
                      default: {
                        const PString& path = recents_[i - 5];
                        r.title = paths::base(path.c_str());
                        r.icon = Icon::kClock;
                        const PString folder = paths::parent(path.c_str());
                        snprintf(s, n, "%s", paths::base(folder.c_str()));
                        r.detail = s;
                        break;
                      }
                    }
                    return r;
                  });
}

// ------------------------------------------------------------------ load / save

void EditorApp::beginLoad(const char* path) {
  sheet_.close();
  if (!source_.open(path)) {
    toast("Não foi possível abrir o arquivo", theme::kError);
    if (openedWithFile_ && mode_ == Mode::kStart) services_->apps->pop();
    return;
  }
  path_.assign(path);
  lang_ = syntax::forPath(path);
  buffer_.beginIndex(&source_);
  cursor_ = top_ = 0;
  matchLine_ = SIZE_MAX;
  mode_ = Mode::kLoading;
  invalidate();
}

bool EditorApp::saveTo(const PString& target) {
  FileOps* files = services_->files;
  if (files == nullptr || !files->available()) {
    toast("MicroSD indisponível", theme::kError);
    return false;
  }
  if (static_cast<uint64_t>(buffer_.byteSize()) + 32768 > files->freeBytes()) {
    toast("Espaço insuficiente no MicroSD", theme::kError);
    return false;
  }
  PString temp = target;
  temp += ".tmp";
  SdTextSink sink(services_->spi);
  bool ok = sink.open(temp.c_str());
  ok = ok && buffer_.write(sink);
  ok = sink.close() && ok;
  if (!ok) {
    buffer_.abortSave();
    files->removeFile(temp.c_str());
    toast("Falha ao gravar no MicroSD", theme::kError);
    return false;
  }
  const bool same = target == path_;
  if (same) source_.close();
  if (!files->commitReplace(temp.c_str(), target.c_str())) {
    buffer_.abortSave();
    if (same) source_.open(path_.c_str());
    files->removeFile(temp.c_str());
    toast("Falha ao substituir o arquivo", theme::kError);
    return false;
  }
  const PString previous = path_;
  source_.close();
  if (!source_.open(target.c_str())) {
    // The new file is on the card; reopen it later from the file manager.
    buffer_.abortSave();
    source_.open(previous.c_str());
    toast("Salvo, mas não foi possível reabrir", theme::kWarning);
    return false;
  }
  buffer_.commitSave(&source_);
  path_ = target;
  lang_ = syntax::forPath(path_.c_str());
  rememberRecent(path_.c_str());
  return true;
}

void EditorApp::saveAs() {
  const PString start = paths::parent(path_.c_str());
  picker_.openFolder("Salvar em", start.c_str(), [this](const PString& folder) {
    Keyboard::Options options;
    options.prompt = "Salvar como";
    options.initial = paths::base(path_.c_str());
    options.maxBytes = 96;
    keyboard_.open(options, [this, folder](bool accepted, const String& text) {
      if (!accepted) return;
      if (!paths::validName(text.c_str())) {
        toast("Nome inválido", theme::kError);
        return;
      }
      const PString target = paths::join(folder.c_str(), text.c_str());
      if (target != path_ && services_->files->exists(target.c_str())) {
        toast("Já existe um arquivo com esse nome", theme::kWarning);
        return;
      }
      if (saveTo(target)) toast("Salvo", theme::kGood);
    });
    services_->apps->push(&keyboard_);
  });
  services_->apps->push(&picker_);
}

void EditorApp::requestClose() {
  if (!buffer_.modified()) {
    closeEditor();
    return;
  }
  sheet_.open("Há alterações não salvas");
  sheet_.add(kSaveAndClose, Icon::kCheck, "Salvar e fechar");
  sheet_.add(kDiscardAndClose, Icon::kTrash, "Fechar sem salvar", nullptr, theme::kError);
  sheet_.add(kNone, Icon::kEditor, "Continuar editando");
  invalidate();
}

void EditorApp::closeEditor() {
  sheet_.close();
  if (openedWithFile_) {
    services_->apps->pop();  // onExit() frees the document
    return;
  }
  showStart();
}

// ------------------------------------------------------------------ editing

void EditorApp::moveCursor(int32_t delta) {
  const int32_t last = static_cast<int32_t>(buffer_.lineCount()) - 1;
  int32_t next = static_cast<int32_t>(cursor_) + delta;
  next = next < 0 ? 0 : (next > last ? last : next);
  cursor_ = static_cast<size_t>(next);
  ensureVisible();
  invalidate();
}

void EditorApp::ensureVisible() {
  Gfx& gfx = *services_->gfx;
  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  const int16_t visible = kAreaHeight / rowHeight;
  const int16_t columns = 34;
  int16_t cursorRows = static_cast<int16_t>(buffer_.lineLength(cursor_) / columns + 1);
  if (cursorRows > kMaxCursorRows) cursorRows = kMaxCursorRows;
  if (cursor_ < top_) top_ = cursor_;
  while (top_ < cursor_ && static_cast<int16_t>(cursor_ - top_) + cursorRows > visible) ++top_;
}

// Notes are written with predictions; code, key by key.
Keyboard::Kind EditorApp::lineKind() const {
  return lang_ == syntax::Lang::kPlain || lang_ == syntax::Lang::kMarkdown ? Keyboard::Kind::kText
                                                                          : Keyboard::Kind::kCode;
}

void EditorApp::editLine(size_t index) {
  if (buffer_.lineLength(index) > kLineEditMax) {
    toast("Linha longa demais para editar aqui", theme::kWarning);
    return;
  }
  PString text;
  buffer_.line(index, text);
  Keyboard::Options options;
  options.prompt = "Editar linha";
  options.kind = lineKind();
  options.initial = String(text.c_str());
  options.multiline = true;
  options.maxBytes = kLineEditMax;
  keyboard_.open(options, [this, index](bool accepted, const String& value) {
    if (!accepted) return;
    PVector<PString> lines;
    TextBuffer::splitLines(value.c_str(), value.length(), lines);
    buffer_.replaceLines(index, 1, lines);
    cursor_ = index;
    ensureVisible();
  });
  services_->apps->push(&keyboard_);
}

void EditorApp::insertLine(size_t index) {
  Keyboard::Options options;
  options.prompt = "Nova linha";
  options.kind = lineKind();
  options.multiline = true;
  options.maxBytes = kLineEditMax;
  keyboard_.open(options, [this, index](bool accepted, const String& value) {
    if (!accepted) return;
    PVector<PString> lines;
    TextBuffer::splitLines(value.c_str(), value.length(), lines);
    buffer_.insertLines(index, lines);
    cursor_ = index;
    ensureVisible();
  });
  services_->apps->push(&keyboard_);
}

void EditorApp::openMainMenu() {
  char detail[28];
  sheet_.open(paths::base(path_.c_str()));
  sheet_.add(kLineMenu, Icon::kPencil, "Linha…");
  if (buffer_.undoDepth() > 0) {
    snprintf(detail, sizeof(detail), "%u", static_cast<unsigned>(buffer_.undoDepth()));
    sheet_.add(kUndo, Icon::kRefresh, "Desfazer", detail);
  }
  sheet_.add(kGoto, Icon::kChevronRight, "Ir para a linha…");
  sheet_.add(kFind, Icon::kSearch, "Buscar…");
  if (!query_.empty()) sheet_.add(kFindNext, Icon::kSearch, "Buscar próxima", query_.c_str());
  sheet_.add(kReplace, Icon::kPencil, "Substituir…");
  sheet_.add(kSave, Icon::kCheck, "Salvar", buffer_.modified() ? "não salvo" : nullptr,
             buffer_.modified() ? theme::kAccent : 0);
  sheet_.add(kSaveAs, Icon::kFolder, "Salvar como…");
  sheet_.add(kAskAi, Icon::kAi, "Pedir alteração à IA…");
  sheet_.add(kAnalyze, Icon::kChat, "Analisar no chat");
  ScriptRunner::Lang scriptLang;
  if (services_->scriptsApp != nullptr && ScriptRunner::langForPath(path_.c_str(), scriptLang)) {
    sheet_.add(kRun, Icon::kPlay, "Executar", ScriptRunner::engineName(scriptLang), theme::kAccent);
  }
  if (services_->usbApp != nullptr) sheet_.add(kTypeUsb, Icon::kKeyboard, "Digitar no computador", "teclado USB");
  sheet_.add(kInfo, Icon::kInfo, "Informações");
  sheet_.add(kClose, Icon::kCross, "Fechar");
  invalidate();
}

void EditorApp::openLineMenu() {
  char heading[32];
  snprintf(heading, sizeof(heading), "Linha %u", static_cast<unsigned>(cursor_ + 1));
  sheet_.open(heading);
  sheet_.add(kInsertBelow, Icon::kPlus, "Inserir linha abaixo");
  sheet_.add(kInsertAbove, Icon::kPlus, "Inserir linha acima");
  sheet_.add(kDuplicate, Icon::kCopy, "Duplicar");
  sheet_.add(kCopyLine, Icon::kCopy, "Copiar");
  sheet_.add(kCutLine, Icon::kScissors, "Recortar");
  if (services_->clipboard != nullptr && !services_->clipboard->empty()) {
    sheet_.add(kPaste, Icon::kAttach, "Colar abaixo");
  }
  sheet_.add(kDeleteLine, Icon::kTrash, "Apagar linha", nullptr, theme::kError);
  invalidate();
}

void EditorApp::askFind(bool replace) {
  Keyboard::Options options;
  options.prompt = replace ? "Substituir: procurar" : "Buscar";
  options.initial = String(query_.c_str());
  options.maxBytes = 120;
  keyboard_.open(options, [this, replace](bool accepted, const String& text) {
    if (!accepted || text.length() == 0) return;
    query_.assign(text.c_str());
    if (!replace) {
      findNext(false);
      return;
    }
    Keyboard::Options next;
    next.prompt = "Substituir por";
    next.initial = String(replacement_.c_str());
    next.maxBytes = 120;
    keyboard_.open(next, [this](bool ok, const String& value) {
      if (!ok) return;
      replacement_.assign(value.c_str());
      sheet_.open("Substituir");
      sheet_.add(kReplaceLine, Icon::kEditor, "Só na linha atual");
      sheet_.add(kReplaceAll, Icon::kCode, "Em todo o arquivo");
      invalidate();
    });
    // The first keyboard is closing; push the second one after it.
    services_->apps->push(&keyboard_);
  });
  services_->apps->push(&keyboard_);
}

void EditorApp::findNext(bool fromStart) {
  if (query_.empty()) return;
  size_t line = 0;
  size_t column = 0;
  const size_t fromLine = fromStart ? 0 : cursor_;
  const size_t fromColumn = fromStart ? 0 : (matchLine_ == cursor_ ? matchColumn_ + 1 : 0);
  if (!buffer_.find(query_.c_str(), false, fromLine, fromColumn, line, column)) {
    matchLine_ = SIZE_MAX;
    toast("Não encontrado", theme::kWarning);
    return;
  }
  matchLine_ = line;
  matchColumn_ = column;
  cursor_ = line;
  ensureVisible();
  invalidate();
}

void EditorApp::showInfo() {
  char detail[28];
  sheet_.open(path_.c_str());
  snprintf(detail, sizeof(detail), "%u", static_cast<unsigned>(buffer_.lineCount()));
  sheet_.add(kNone, Icon::kInfo, "Linhas", detail);
  FilePicker::formatSize(buffer_.byteSize(), detail, sizeof(detail));
  sheet_.add(kNone, Icon::kSd, "Tamanho", detail);
  snprintf(detail, sizeof(detail), "%s%s", buffer_.ending() == TextBuffer::Ending::kCrLf ? "CRLF" : "LF",
           buffer_.mixedEndings() ? " (misto)" : "");
  sheet_.add(kNone, Icon::kEditor, "Fim de linha", detail);
  sheet_.add(kNone, Icon::kEditor, "Codificação", buffer_.hasBom() ? "UTF-8 com BOM" : "UTF-8");
  sheet_.add(kNone, Icon::kCode, "Linguagem", syntax::label(lang_));
  sheet_.add(kNone, Icon::kCheck, "Alterações", buffer_.modified() ? "não salvas" : "salvas");
  invalidate();
}

void EditorApp::runAction(int action) {
  Clipboard* clipboard = services_->clipboard;
  switch (action) {
    case kLineMenu:
      openLineMenu();
      break;
    case kInsertBelow:
      insertLine(cursor_ + 1);
      break;
    case kInsertAbove:
      insertLine(cursor_);
      break;
    case kDuplicate: {
      PVector<PString> lines(1);
      buffer_.line(cursor_, lines[0]);
      buffer_.insertLines(cursor_ + 1, lines);
      moveCursor(1);
      break;
    }
    case kDeleteLine:
      buffer_.deleteLines(cursor_, 1);
      moveCursor(0);
      toast("Linha apagada (desfazer no menu)");
      break;
    case kCopyLine:
    case kCutLine:
      if (clipboard != nullptr) {
        buffer_.line(cursor_, clipboard->text);
        toast(action == kCopyLine ? "Linha copiada" : "Linha recortada", theme::kGood);
        if (action == kCutLine) {
          buffer_.deleteLines(cursor_, 1);
          moveCursor(0);
        }
      }
      break;
    case kPaste:
      if (clipboard != nullptr && !clipboard->empty()) {
        PVector<PString> lines;
        TextBuffer::splitLines(clipboard->text.data(), clipboard->text.size(), lines);
        buffer_.insertLines(cursor_ + 1, lines);
        moveCursor(1);
      }
      break;
    case kUndo:
      if (buffer_.undo()) {
        moveCursor(0);
        toast("Desfeito");
      }
      break;
    case kGoto: {
      Keyboard::Options options;
      options.prompt = "Ir para a linha";
      options.maxBytes = 8;
      options.kind = Keyboard::Kind::kCode;
      options.digits = true;
      keyboard_.open(options, [this](bool accepted, const String& text) {
        if (!accepted) return;
        const long target = text.toInt();
        if (target < 1) return;
        cursor_ = 0;
        moveCursor(static_cast<int32_t>(target - 1));
      });
      services_->apps->push(&keyboard_);
      break;
    }
    case kFind:
      askFind(false);
      break;
    case kFindNext:
      findNext(false);
      break;
    case kReplace:
      askFind(true);
      break;
    case kReplaceLine: {
      PString text;
      buffer_.line(cursor_, text);
      size_t at = SIZE_MAX;
      for (size_t i = 0; i + query_.size() <= text.size(); ++i) {
        if (strncasecmp(text.c_str() + i, query_.c_str(), query_.size()) == 0) {
          at = i;
          break;
        }
      }
      if (at == SIZE_MAX) {
        toast("Não está nesta linha", theme::kWarning);
        break;
      }
      PVector<PString> lines(1);
      lines[0] = text.substr(0, at);
      lines[0] += replacement_;
      lines[0] += text.substr(at + query_.size());
      buffer_.replaceLines(cursor_, 1, lines);
      toast("Substituído", theme::kGood);
      break;
    }
    case kReplaceAll: {
      const size_t count = buffer_.replaceAll(query_.c_str(), replacement_.c_str(), false);
      char message[48];
      snprintf(message, sizeof(message), count == 0 ? "Nada encontrado" : "%u substituições",
               static_cast<unsigned>(count));
      toast(message, count == 0 ? theme::kWarning : theme::kGood);
      break;
    }
    case kSave:
      if (saveTo(path_)) {
        toast("Salvo", theme::kGood);
        if (closeAfterSave_) closeEditor();
      }
      closeAfterSave_ = false;
      break;
    case kSaveAs:
      saveAs();
      break;
    case kAskAi:
      askAi();
      break;
    case kAnalyze:
      analyzeInChat();
      break;
    case kTypeUsb:
      typeOnComputer();
      break;
    case kRun:
      runScript();
      break;
    case kInfo:
      showInfo();
      break;
    case kClose:
      requestClose();
      break;
    case kSaveAndClose:
      closeAfterSave_ = true;
      runAction(kSave);
      break;
    case kDiscardAndClose:
      closeEditor();
      break;
    case kApply:
      applyProposal();
      break;
    case kApplyAsNew:
      saveProposalAs();
      break;
    case kAskAgain:
      mode_ = Mode::kEdit;
      current_.clear();
      proposed_.clear();
      review_.clear();
      askAi();
      break;
    case kDiscardProposal:
      mode_ = Mode::kEdit;
      current_.clear();
      proposed_.clear();
      review_.clear();
      toast("Proposta descartada");
      break;
    default:
      break;
  }
  invalidate();
}

bool EditorApp::handleEdit(const InputEvent& event) {
  switch (event.type) {
    case InputEventType::kRotateClockwise:
    case InputEventType::kRotateCounterClockwise: {
      const uint32_t now = millis();
      const uint32_t gap = now - lastRotate_;
      lastRotate_ = now;
      const int32_t step = gap < 35 ? 5 : (gap < 80 ? 2 : 1);
      moveCursor(event.type == InputEventType::kRotateClockwise ? step : -step);
      return true;
    }
    case InputEventType::kPrimaryClick:
      editLine(cursor_);
      return true;
    case InputEventType::kPrimaryLongPress:
      openMainMenu();
      return true;
    case InputEventType::kBackClick:
      requestClose();
      return true;
    case InputEventType::kBackLongPress:
      if (buffer_.modified()) {
        requestClose();
        return true;
      }
      return false;  // straight to the launcher
    default:
      return false;
  }
}

bool EditorApp::handle(const InputEvent& event) {
  if (sheet_.isOpen()) {
    const int result = sheet_.handle(event);
    if (result >= 0) {
      runAction(result);
    } else {
      invalidate();
    }
    return true;
  }
  switch (mode_) {
    case Mode::kStart:
      return handleStart(event);
    case Mode::kLoading:
      if (event.type == InputEventType::kBackClick) {
        showStart();
        if (openedWithFile_) services_->apps->pop();
      }
      return true;
    case Mode::kEdit:
      return handleEdit(event);
    case Mode::kAiWaiting:
      if (event.type == InputEventType::kBackClick || event.type == InputEventType::kBackLongPress) {
        ai_->cancel();
        toast("Cancelando…");
      }
      return true;
    case Mode::kReview:
      return handleReview(event);
  }
  return false;
}

void EditorApp::tick() {
  if (mode_ == Mode::kLoading) {
    bool done = false;
    if (!buffer_.indexStep(48 * 1024, done)) {
      toast(buffer_.error(), theme::kError);
      source_.close();
      loadLine_ = 0;
      loadAi_.clear();
      if (openedWithFile_) {
        services_->apps->pop();
      } else {
        showStart();
      }
      return;
    }
    if (done) {
      mode_ = Mode::kEdit;
      rememberRecent(path_.c_str());
      ensureVisible();
      if (loadLine_ > 0 || !loadAi_.empty()) {
        const uint32_t line = loadLine_;
        const PString request = loadAi_;
        loadLine_ = 0;
        loadAi_.clear();
        jumpAndAsk(line, request);
      }
    }
    invalidate();
  } else if (mode_ == Mode::kAiWaiting) {
    if (ai_->takeText(aiText_) > 0) invalidate();
    if (ai_->finished()) finishAi();
    invalidate();
  }
}

// ------------------------------------------------------------------ drawing

int16_t EditorApp::drawLine(Gfx& gfx, size_t index, int16_t y, int16_t maxRows, bool cursor) {
  Canvas& c = gfx.canvas();
  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  const int16_t charWidth = max<int16_t>(1, gfx.advance(Font::kMono, 'M'));
  char number[12];
  snprintf(number, sizeof(number), "%u", static_cast<unsigned>(buffer_.lineCount()));
  const int16_t gutter = gfx.textWidth(number, Font::kSmall) + 8;
  const int16_t textX = gutter + 4;
  const size_t columns = static_cast<size_t>((theme::kWidth - textX - 6) / charWidth);

  buffer_.line(index, scratch_, cursor ? kLineEditMax : 400);
  PString text;
  expandTabs(scratch_, text);
  syntax::highlight(lang_, text.data(), text.size(), spans_);

  // Row boundaries (byte offsets).
  size_t rowStarts[kMaxCursorRows + 1];
  int16_t rows = 0;
  size_t at = 0;
  do {
    rowStarts[rows++] = at;
    at = advanceColumns(text, at, columns);
  } while (cursor && at < text.size() && rows < maxRows);
  rowStarts[rows] = at;
  const bool clipped = at < text.size();

  const int16_t height = rows * rowHeight;
  if (cursor) c.fillRect(0, y, theme::kWidth, height, theme::kSurfaceHigh);

  // Line number.
  snprintf(number, sizeof(number), "%u", static_cast<unsigned>(index + 1));
  gfx.text(number, gutter - 2, y + 1, Font::kSmall, cursor ? theme::kAccent : theme::kTextFaint,
           TR_DATUM);

  // Search match on this line.
  if (index == matchLine_ && !query_.empty()) {
    // Columns of the match in the expanded text (tabs shift positions).
    PString before;
    expandTabs(scratch_.substr(0, std::min(matchColumn_, scratch_.size())), before);
    const size_t startColumn = utf8::count(before.c_str());
    const size_t length = utf8::count(query_.c_str());
    for (int16_t r = 0; r < rows; ++r) {
      const size_t rowFirst = static_cast<size_t>(r) * columns;
      const size_t rowLast = rowFirst + columns;
      const size_t from = std::max(startColumn, rowFirst);
      const size_t to = std::min(startColumn + length, rowLast);
      if (from < to) {
        c.fillRect(textX + static_cast<int16_t>((from - rowFirst) * charWidth), y + r * rowHeight,
                   static_cast<int16_t>((to - from) * charWidth), rowHeight, theme::kAccentDim);
      }
    }
  }

  for (int16_t r = 0; r < rows; ++r) {
    const size_t rowStart = rowStarts[r];
    const size_t rowEnd = rowStarts[r + 1];
    int16_t x = textX;
    for (const syntax::Span& span : spans_) {
      const size_t s = std::max<size_t>(span.start, rowStart);
      const size_t e = std::min<size_t>(span.start + span.length, rowEnd);
      if (s >= e) continue;
      gfx.textN(text.data() + s, e - s, x, y + r * rowHeight, Font::kMono, colorFor(span.kind));
      x += gfx.measure(text.data() + s, e - s, Font::kMono);
    }
  }
  if (clipped) {
    c.fillRect(theme::kWidth - 8, y, 8, rowHeight, cursor ? theme::kSurfaceHigh : theme::kBackground);
    gfx.text("›", theme::kWidth - 7, y, Font::kSmall, theme::kAccent);
  }
  return height;
}

void EditorApp::drawEdit(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);

  // Header.
  char info[40];
  snprintf(info, sizeof(info), "Ln %u/%u · %s", static_cast<unsigned>(cursor_ + 1),
           static_cast<unsigned>(buffer_.lineCount()), syntax::label(lang_));
  const int16_t infoWidth = gfx.textWidth(info, Font::kSmall);
  gfx.text(info, theme::kWidth - theme::kPadding, theme::kContentTop + 2, Font::kSmall,
           theme::kTextMuted, TR_DATUM);
  const PString folder = paths::parent(path_.c_str());
  gfx.textFit(folder.c_str(), theme::kPadding, theme::kContentTop + 2,
              theme::kWidth - 2 * theme::kPadding - infoWidth - 8, Font::kSmall, theme::kTextFaint);
  c.drawFastHLine(0, kAreaTop - 1, theme::kWidth, theme::kSurface);

  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  int16_t y = kAreaTop;
  for (size_t i = top_; i < buffer_.lineCount() && y < theme::kHeight; ++i) {
    const bool cursor = i == cursor_;
    const int16_t room = (theme::kHeight - y) / rowHeight;
    y += drawLine(gfx, i, y, cursor ? std::min<int16_t>(kMaxCursorRows, max<int16_t>(1, room)) : 1,
                  cursor);
  }
  gfx.scrollbar(theme::kWidth - 3, kAreaTop + 2, kAreaHeight - 4,
                static_cast<int32_t>(buffer_.lineCount()), kAreaHeight / rowHeight,
                static_cast<int32_t>(top_));
}

void EditorApp::draw(Gfx& gfx) {
  switch (mode_) {
    case Mode::kStart:
      drawStart(gfx);
      break;
    case Mode::kLoading: {
      gfx.canvas().fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight,
                            theme::kBackground);
      char line[48];
      snprintf(line, sizeof(line), "%u%%", static_cast<unsigned>(buffer_.indexProgress() * 100));
      overlay::card(gfx, paths::base(path_.c_str()), "Abrindo…", line, buffer_.indexProgress());
      break;
    }
    case Mode::kEdit:
      drawEdit(gfx);
      break;
    case Mode::kAiWaiting: {
      drawEdit(gfx);
      char line[48];
      snprintf(line, sizeof(line), "%u caracteres recebidos", static_cast<unsigned>(aiText_.size()));
      overlay::card(gfx, "A IA está trabalhando", AiService::stateLabel(ai_->state()), line);
        break;
    }
    case Mode::kReview:
      drawReview(gfx);
      break;
  }
  sheet_.draw(gfx);
}

// ------------------------------------------------------------------ AI

void EditorApp::askAi() {
  if (ai_->busy()) {
    toast("A IA está ocupada com outro pedido", theme::kWarning);
    return;
  }
  if (buffer_.byteSize() > kAiMaxBytes) {
    toast("Arquivo acima de 64 KB: grande demais para a IA", theme::kWarning);
    return;
  }
  Keyboard::Options options;
  options.prompt = "O que a IA deve mudar?";
  options.initial = String(aiInstruction_.c_str());
  options.multiline = true;
  options.maxBytes = 1500;
  options.okLabel = "Pedir";
  options.kind = Keyboard::Kind::kText;
  keyboard_.open(options, [this](bool accepted, const String& text) {
    if (!accepted || text.length() == 0) return;
    aiInstruction_.assign(text.c_str());
    startAi(aiInstruction_);
  });
  services_->apps->push(&keyboard_);
}

void EditorApp::startAi(const PString& instruction) {
  PString content;
  content.reserve(buffer_.byteSize() + 16);
  size_t longestRun = 0;
  PString line;
  for (size_t i = 0; i < buffer_.lineCount(); ++i) {
    buffer_.line(i, line);
    size_t run = 0;
    for (char c : line) {
      run = c == '`' ? run + 1 : 0;
      if (run > longestRun) longestRun = run;
    }
    content += line;
    content += '\n';
  }
  // The fence must be longer than any run of backticks inside the file.
  const PString fence(std::max<size_t>(3, longestRun + 1), '`');
  ChatMessage message;
  message.role = ChatRole::kUser;
  message.text = "Pedido: ";
  message.text += instruction;
  message.text += "\n\nArquivo `";
  message.text += paths::base(path_.c_str());
  message.text += "` (linguagem: ";
  message.text += syntax::label(lang_);
  message.text += "):\n";
  message.text += fence;
  message.text += "\n";
  message.text += content;
  message.text += fence;
  ScriptRunner::Lang scriptLang;
  if (ScriptRunner::langForPath(path_.c_str(), scriptLang)) {
    message.text += "\n\n";
    message.text += ScriptRunner::aiRuntimeNote(scriptLang);
  }
  aiChat_.clear();
  aiChat_.messages.push_back(std::move(message));
  aiText_.clear();
  if (!ai_->startChat(aiChat_, kEditorSystem)) {
    toast(ai_->reply().error.c_str(), theme::kError);
    ai_->acknowledge();
    return;
  }
  mode_ = Mode::kAiWaiting;
  services_->rgb->setActivity(true, theme::kLedAccent);
  invalidate();
}

void EditorApp::finishAi() {
  services_->rgb->setActivity(false, 0);
  const AiReply& reply = ai_->reply();
  mode_ = Mode::kEdit;
  if (ai_->state() == AiService::State::kCancelled) {
    ai_->acknowledge();
    toast("Pedido cancelado");
    return;
  }
  if (!reply.error.empty() || reply.refused) {
    toast(!reply.error.empty() ? reply.error.c_str() : reply.notice.c_str(), theme::kError);
    ai_->acknowledge();
    return;
  }
  const PString text = reply.text;
  truncated_ = reply.truncated;
  ai_->acknowledge();

  // The first fenced block holds the new file; the rest is the explanation.
  size_t codeStart = PString::npos;
  size_t codeEnd = PString::npos;
  size_t fenceLength = 0;
  size_t openLine = 0;
  size_t afterFence = PString::npos;
  size_t position = 0;
  while (position <= text.size()) {
    size_t end = text.find('\n', position);
    if (end == PString::npos) end = text.size();
    size_t first = position;
    while (first < end && (text[first] == ' ' || text[first] == '\t')) ++first;
    size_t ticks = 0;
    while (first + ticks < end && text[first + ticks] == '`') ++ticks;
    if (ticks >= 3) {
      if (codeStart == PString::npos) {
        fenceLength = ticks;
        openLine = position;
        codeStart = end < text.size() ? end + 1 : end;
      } else if (ticks >= fenceLength && first + ticks == end) {
        codeEnd = position;
        afterFence = end < text.size() ? end + 1 : end;
        break;
      }
    }
    if (end >= text.size()) break;
    position = end + 1;
  }

  PString code;
  aiNotes_.clear();
  if (codeStart == PString::npos) {
    code = text;
  } else if (codeEnd == PString::npos) {
    code = text.substr(codeStart);
    truncated_ = true;
  } else {
    code = text.substr(codeStart, codeEnd - codeStart);
    aiNotes_ = text.substr(0, openLine);
    aiNotes_ += ' ';
    aiNotes_ += text.substr(afterFence);
  }
  for (char& ch : aiNotes_) {
    if (ch == '\n' || ch == '\r') ch = ' ';
  }
  if (!code.empty() && code.back() == '\n') code.pop_back();
  while (!aiNotes_.empty() && aiNotes_.back() == ' ') aiNotes_.pop_back();
  while (!aiNotes_.empty() && aiNotes_.front() == ' ') aiNotes_.erase(0, 1);

  TextBuffer::splitLines(code.data(), code.size(), proposed_);
  current_.clear();
  current_.resize(buffer_.lineCount());
  for (size_t i = 0; i < current_.size(); ++i) buffer_.line(i, current_[i]);
  diff::lines(current_, proposed_, runs_);
  stats_ = diff::stats(runs_);
  if (stats_.inserted == 0 && stats_.deleted == 0) {
    toast("A IA não propôs mudanças", theme::kWarning);
    current_.clear();
    proposed_.clear();
    return;
  }
  buildReview();
  reviewTop_ = 0;
  mode_ = Mode::kReview;
}

void EditorApp::buildReview() {
  // Every line of the diff, then keep only changes and 2 lines around them.
  PVector<ReviewRow> all;
  for (const diff::Run& run : runs_) {
    for (uint32_t k = 0; k < run.count; ++k) {
      ReviewRow row;
      if (run.op == diff::Op::kEqual) {
        row = ReviewRow{ReviewRow::kContext, run.a + k, run.a + k};
      } else if (run.op == diff::Op::kDelete) {
        row = ReviewRow{ReviewRow::kDeleted, run.a + k, run.a + k};
      } else {
        row = ReviewRow{ReviewRow::kInserted, run.b + k, run.b + k};
      }
      all.push_back(row);
    }
  }
  constexpr size_t kContext = 2;
  PVector<uint8_t> keep(all.size(), 0);
  for (size_t i = 0; i < all.size(); ++i) {
    if (all[i].kind == ReviewRow::kContext) continue;
    const size_t from = i >= kContext ? i - kContext : 0;
    const size_t to = std::min(all.size(), i + kContext + 1);
    for (size_t k = from; k < to; ++k) keep[k] = 1;
  }
  review_.clear();
  size_t last = SIZE_MAX;
  for (size_t i = 0; i < all.size(); ++i) {
    if (!keep[i]) continue;
    if (last == SIZE_MAX || i != last + 1) {
      review_.push_back(ReviewRow{ReviewRow::kHunk, all[i].line, 0});
    }
    review_.push_back(all[i]);
    last = i;
  }
}

void EditorApp::applyProposal() {
  buffer_.replaceLines(0, buffer_.lineCount(), proposed_);
  size_t first = 0;
  for (const diff::Run& run : runs_) {
    if (run.op != diff::Op::kEqual) {
      first = run.op == diff::Op::kInsert ? run.b : run.a;
      break;
    }
  }
  cursor_ = std::min(first, buffer_.lineCount() - 1);
  ensureVisible();
  current_.clear();
  proposed_.clear();
  review_.clear();
  mode_ = Mode::kEdit;
  toast("Aplicado. Revise e salve (desfazer no menu)", theme::kGood);
}

void EditorApp::saveProposalAs() {
  const PString start = paths::parent(path_.c_str());
  picker_.openFolder("Salvar proposta em", start.c_str(), [this](const PString& folder) {
    PString suggested(paths::base(path_.c_str()));
    const char* ext = paths::extension(path_.c_str());
    if (ext[0] != '\0') suggested.resize(suggested.size() - strlen(ext) - 1);
    suggested += "-ia";
    if (ext[0] != '\0') {
      suggested += '.';
      suggested += ext;
    }
    Keyboard::Options options;
    options.prompt = "Nome do novo arquivo";
    options.initial = String(suggested.c_str());
    options.maxBytes = 96;
    keyboard_.open(options, [this, folder](bool accepted, const String& text) {
      if (!accepted) return;
      if (!paths::validName(text.c_str())) {
        toast("Nome inválido", theme::kError);
        return;
      }
      const PString target = services_->files->uniqueName(folder.c_str(), text.c_str());
      PString body;
      for (const PString& line : proposed_) {
        body += line;
        body += buffer_.ending() == TextBuffer::Ending::kCrLf ? "\r\n" : "\n";
      }
      if (services_->files->writeText(target.c_str(), body.data(), body.size())) {
        char message[64];
        snprintf(message, sizeof(message), "Salvo: %s", paths::base(target.c_str()));
        toast(message, theme::kGood);
      } else {
        toast("Falha ao gravar", theme::kError);
      }
    });
    services_->apps->push(&keyboard_);
  });
  services_->apps->push(&picker_);
}

bool EditorApp::handleReview(const InputEvent& event) {
  const int16_t rowHeight = services_->gfx->height(Font::kMono) + 1;
  const size_t visible = static_cast<size_t>((kAreaHeight - 4) / rowHeight);
  const size_t notesRows = aiNotes_.empty() ? 0 : 1;
  const size_t total = review_.size() + notesRows;
  switch (event.type) {
    case InputEventType::kRotateClockwise:
      if (reviewTop_ + visible < total) ++reviewTop_;
      invalidate();
      return true;
    case InputEventType::kRotateCounterClockwise:
      if (reviewTop_ > 0) --reviewTop_;
      invalidate();
      return true;
    case InputEventType::kPrimaryClick:
    case InputEventType::kPrimaryLongPress: {
      char heading[48];
      snprintf(heading, sizeof(heading), "+%u −%u em %u trecho(s)", static_cast<unsigned>(stats_.inserted),
               static_cast<unsigned>(stats_.deleted), static_cast<unsigned>(stats_.hunks));
      sheet_.open(heading);
      if (truncated_) {
        sheet_.add(kNone, Icon::kInfo, "Resposta incompleta", "não aplicável", theme::kWarning);
      } else {
        sheet_.add(kApply, Icon::kCheck, "Aplicar no editor", nullptr, theme::kGood);
      }
      sheet_.add(kApplyAsNew, Icon::kFolder, "Salvar como novo arquivo…");
      sheet_.add(kAskAgain, Icon::kAi, "Pedir outra alteração…");
      sheet_.add(kDiscardProposal, Icon::kTrash, "Descartar", nullptr, theme::kError);
      invalidate();
      return true;
    }
    case InputEventType::kBackClick:
      runAction(kDiscardProposal);
      return true;
    default:
      return true;
  }
}

void EditorApp::drawReview(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  char header[64];
  snprintf(header, sizeof(header), "Proposta da IA  +%u -%u", static_cast<unsigned>(stats_.inserted),
           static_cast<unsigned>(stats_.deleted));
  gfx.text(header, theme::kPadding, theme::kContentTop + 2, Font::kSmall, theme::kText);
  if (truncated_) {
    gfx.text("incompleta", theme::kWidth - theme::kPadding, theme::kContentTop + 2, Font::kSmall, theme::kWarning,
             TR_DATUM);
  } else {
    gfx.hint("clique: ações", theme::kContentTop, TR_DATUM, theme::kWidth - theme::kPadding, 120);
  }
  c.drawFastHLine(0, kAreaTop - 1, theme::kWidth, theme::kSurface);

  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  const size_t notesRows = aiNotes_.empty() ? 0 : 1;
  int16_t y = kAreaTop + 1;
  for (size_t row = reviewTop_; row < review_.size() + notesRows && y < theme::kHeight; ++row) {
    if (row < notesRows) {
      gfx.textFit(aiNotes_.c_str(), theme::kPadding, y + 1, theme::kWidth - 2 * theme::kPadding,
                  Font::kSmall, theme::kInfo);
      y += rowHeight;
      continue;
    }
    const ReviewRow& r = review_[row - notesRows];
    if (r.kind == ReviewRow::kHunk) {
      char label[32];
      snprintf(label, sizeof(label), "@@ linha %u", static_cast<unsigned>(r.line + 1));
      gfx.text(label, theme::kPadding, y + 1, Font::kSmall, theme::kInfo);
      y += rowHeight;
      continue;
    }
    const PString& source = r.kind == ReviewRow::kInserted ? proposed_[r.index] : current_[r.index];
    uint16_t color = theme::kTextMuted;
    const char* mark = " ";
    if (r.kind == ReviewRow::kDeleted) {
      c.fillRect(0, y, theme::kWidth, rowHeight, theme::kErrorBackground);
      color = theme::kErrorText;
      mark = "-";
    } else if (r.kind == ReviewRow::kInserted) {
      c.fillRect(0, y, theme::kWidth, rowHeight, theme::kGoodBackground);
      color = theme::kGoodText;
      mark = "+";
    }
    gfx.text(mark, 4, y, Font::kMono, color);
    PString text;
    expandTabs(source.size() > 300 ? source.substr(0, 300) : source, text);
    gfx.textFit(text.c_str(), 16, y, theme::kWidth - 22, Font::kMono, color);
    y += rowHeight;
  }
  gfx.scrollbar(theme::kWidth - 3, kAreaTop + 2, kAreaHeight - 4,
                static_cast<int32_t>(review_.size() + notesRows), kAreaHeight / rowHeight,
                static_cast<int32_t>(reviewTop_));
}

void EditorApp::typeOnComputer() {
  // Types the text as it is on screen (saved or not), up to 64 KB.
  if (buffer_.byteSize() > UsbApp::kMaxTypeBytes) {
    toast("Texto acima de 64 KB: use Enviar ao computador em Arquivos", theme::kWarning);
    return;
  }
  PString text;
  PString line;
  for (size_t i = 0; i < buffer_.lineCount(); ++i) {
    if (!buffer_.line(i, line)) {
      toast("Erro ao ler o texto", theme::kError);
      return;
    }
    text += line;
    if (i + 1 < buffer_.lineCount()) text += '\n';
  }
  services_->usbApp->typeText(text.data(), text.size(), path_.empty() ? "documento novo" : paths::base(path_.c_str()));
}

void EditorApp::runScript() {
  // Runs what is on screen, saved or not; the confirmation screen comes first.
  ScriptRunner::Job job;
  if (!ScriptRunner::langForPath(path_.c_str(), job.lang)) return;
  if (buffer_.byteSize() > ScriptsApp::kMaxSourceBytes) {
    toast("Script acima de 256 KB", theme::kWarning);
    return;
  }
  PString line;
  job.source.reserve(buffer_.byteSize() + 1);
  for (size_t i = 0; i < buffer_.lineCount(); ++i) {
    if (!buffer_.line(i, line)) {
      toast("Erro ao ler o texto", theme::kError);
      return;
    }
    job.source += line;
    if (i + 1 < buffer_.lineCount()) job.source += '\n';
  }
  job.name.assign(paths::base(path_.c_str()));
  job.folder = paths::parent(path_.c_str());
  job.path = path_;
  job.fromEditor = true;
  services_->scriptsApp->runJob(std::move(job));
}

void EditorApp::analyzeInChat() {
  if (services_->chatApp == nullptr) return;
  if (buffer_.modified()) {
    toast("Salve antes de enviar ao chat", theme::kWarning);
    return;
  }
  const uint32_t size = source_.size();
  if (size == 0 || size > kAiMaxBytes) {
    toast(size == 0 ? "Arquivo vazio" : "Arquivo acima de 64 KB", theme::kWarning);
    return;
  }
  if (ai_->busy()) {
    toast("A IA está ocupada com outro pedido", theme::kWarning);
    return;
  }
  services_->chatApp->startWithAttachment(path_, size, "text/plain",
                                          "Analise este arquivo e aponte problemas e melhorias.");
  services_->apps->push(services_->chatApp);
}
