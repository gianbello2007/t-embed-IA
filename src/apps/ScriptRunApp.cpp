#include "apps/ScriptRunApp.h"

#include <algorithm>

#include "apps/EditorApp.h"
#include "core/AppManager.h"
#include "core/Clipboard.h"
#include "services/FileOps.h"
#include "ui/Theme.h"

namespace {
constexpr int16_t kHeaderHeight = 22;
constexpr int16_t kFooterHeight = 14;
constexpr int16_t kCardHeight = 46;
constexpr size_t kMaxConsoleBytes = 48 * 1024;
constexpr uint16_t kErrorText = theme::rgb(0xF0, 0x9A, 0x94);

size_t utf8Next(const PString& s, size_t i) {
  ++i;
  while (i < s.size() && (static_cast<uint8_t>(s[i]) & 0xC0) == 0x80) ++i;
  return i;
}

void formatKb(size_t bytes, char* out, size_t size) {
  if (bytes >= 1024 * 1024) {
    snprintf(out, size, "%.1f MB", bytes / (1024.0 * 1024.0));
  } else {
    snprintf(out, size, "%u KB", static_cast<unsigned>((bytes + 1023) / 1024));
  }
}

void formatSeconds(uint32_t ms, char* out, size_t size) {
  if (ms < 10000) {
    snprintf(out, size, "%.2f s", ms / 1000.0);
  } else if (ms < 600000) {
    snprintf(out, size, "%.1f s", ms / 1000.0);
  } else {
    snprintf(out, size, "%u min", static_cast<unsigned>(ms / 60000));
  }
}
}  // namespace

// ------------------------------------------------------------------ setup

void ScriptRunApp::open(ScriptRunner::Job&& job) {
  job_ = std::move(job);
  sourceLines_ = 1;
  for (char c : job_.source) {
    if (c == '\n') ++sourceLines_;
  }
  if (!job_.source.empty() && job_.source.back() == '\n') --sourceLines_;
}

const char* ScriptRunApp::title() const {
  snprintf(title_, sizeof(title_), "%s", job_.name.empty() ? "Script" : job_.name.c_str());
  return title_;
}

void ScriptRunApp::onEnter() {
  phase_ = Phase::kConfirm;
  prefsChanged_ = false;
  sheet_.close();
  lines_.clear();
  wrapped_.clear();
  bytes_ = 0;
  top_ = 0;
  follow_ = true;
  rebuildConfirm();
  list_.reset(rowCount_);
}

void ScriptRunApp::onResume() {
  rebuildConfirm();
  list_.setCount(rowCount_);
  invalidate();
}

void ScriptRunApp::onExit() {
  // Never keep a script running behind another screen.
  if (runner_->running()) runner_->stop();
  if (prefsChanged_) runner_->savePrefs();
  prefsChanged_ = false;
  sheet_.close();
  // The task ends within a few milliseconds of a stop; the result is not
  // shown any more, so release it as soon as it arrives (tick of the next
  // run, or finish() below when it is already done).
  runner_->finish();
  PVector<Line>().swap(lines_);
  PVector<Row>().swap(wrapped_);
}

bool ScriptRunApp::canOpenEditor() const {
  // Not when the editor is already open further down (it is the one that
  // started an AI chat, for example): it would be on the stack twice.
  return !job_.path.empty() && services_ != nullptr && services_->editorApp != nullptr &&
         !services_->apps->contains(services_->editorApp);
}

void ScriptRunApp::rebuildConfirm() {
  rowCount_ = 0;
  rows_[rowCount_++] = kRun;
  rows_[rowCount_++] = kFiles;
  rows_[rowCount_++] = kLeds;
  rows_[rowCount_++] = kTimeout;
  rows_[rowCount_++] = kMemory;
  if (!job_.fromEditor && canOpenEditor()) rows_[rowCount_++] = kEdit;
  rows_[rowCount_++] = kCancel;
}

// ------------------------------------------------------------------ confirm

ListRow ScriptRunApp::confirmRow(uint16_t index, char* scratch, size_t size) {
  const ScriptRunner::Prefs& p = runner_->prefs();
  ListRow row;
  row.hasIcon = true;
  switch (rows_[index]) {
    case kRun:
      row.title = "Executar agora";
      row.icon = Icon::kPlay;
      row.titleColor = theme::kAccent;
      break;
    case kFiles:
      row.title = "Arquivos";
      row.icon = Icon::kFolder;
      row.detail = ScriptRunner::filesLabel(p.files);
      row.detailColor = p.files == ScriptSandbox::Files::kReadWrite ? theme::kWarning : 0;
      break;
    case kLeds:
      row.title = "LEDs";
      row.icon = Icon::kLab;
      row.detail = p.leds ? "permitir" : "não";
      break;
    case kTimeout:
      row.title = "Tempo máximo";
      row.icon = Icon::kSettings;
      ScriptRunner::timeoutLabel(p.timeout, scratch, size);
      row.detail = scratch;
      break;
    case kMemory:
      row.title = "Memória";
      row.icon = Icon::kSystem;
      formatKb(static_cast<size_t>(ScriptRunner::kHeapKb[p.heap]) * 1024, scratch, size);
      row.detail = scratch;
      break;
    case kEdit:
      row.title = "Abrir no editor";
      row.icon = Icon::kEditor;
      break;
    case kCancel:
      row.title = "Cancelar";
      row.icon = Icon::kCross;
      break;
  }
  return row;
}

void ScriptRunApp::choose(ConfirmRow row) {
  ScriptRunner::Prefs& p = runner_->prefs();
  switch (row) {
    case kRun:
      start();
      return;
    case kFiles:
      p.files = static_cast<ScriptSandbox::Files>((static_cast<uint8_t>(p.files) + 1) % 3);
      break;
    case kLeds:
      p.leds = !p.leds;
      break;
    case kTimeout:
      p.timeout = static_cast<uint8_t>((p.timeout + 1) % ScriptRunner::kTimeoutCount);
      break;
    case kMemory:
      p.heap = static_cast<uint8_t>((p.heap + 1) % ScriptRunner::kHeapCount);
      break;
    case kEdit:
      services_->editorApp->openFile(job_.path.c_str());
      services_->apps->replace(services_->editorApp);
      return;
    case kCancel:
      services_->apps->pop();
      return;
  }
  prefsChanged_ = true;
  invalidate();
}

void ScriptRunApp::start() {
  if (prefsChanged_) {
    runner_->savePrefs();
    prefsChanged_ = false;
  }
  runner_->finish();  // a previous result not acknowledged yet
  ScriptRunner::Job copy;
  copy.lang = job_.lang;
  copy.source = job_.source;
  copy.name = job_.name;
  copy.folder = job_.folder;
  copy.path = job_.path;
  copy.fromAi = job_.fromAi;
  copy.fromEditor = job_.fromEditor;
  char why[96];
  if (!runner_->start(std::move(copy), why, sizeof(why))) {
    services_->apps->toast(why, theme::kError, 3000);
    return;
  }
  lines_.clear();
  wrapped_.clear();
  bytes_ = 0;
  top_ = 0;
  follow_ = true;
  dirty_ = false;
  memset(&result_, 0, sizeof(result_));
  phase_ = Phase::kRunning;
  invalidate();
}

// ------------------------------------------------------------------ console model

void ScriptRunApp::append(uint8_t stream, const PString& text) {
  size_t i = 0;
  const size_t n = text.size();
  while (i < n) {
    size_t j = i;
    while (j < n && text[j] != '\n') ++j;
    if (lines_.empty() || lines_.back().closed || lines_.back().stream != stream) {
      if (!lines_.empty() && !lines_.back().closed) lines_.back().closed = true;  // stream changed
      Line line;
      line.stream = stream;
      lines_.push_back(std::move(line));
    }
    Line& line = lines_.back();
    for (size_t k = i; k < j; ++k) {
      const char c = text[k];
      if (c == '\r') continue;
      if (c == '\t') {
        line.text.append(4 - (line.text.size() % 4), ' ');
      } else {
        line.text += c;
      }
    }
    bytes_ += j - i;
    if (j < n) line.closed = true;  // ended by '\n'
    const size_t index = lines_.size() - 1;
    if (!dirty_ || index < dirtyFrom_) dirtyFrom_ = index;
    dirty_ = true;
    i = j + 1;
  }
  if (bytes_ > kMaxConsoleBytes) trim();
}

void ScriptRunApp::trim() {
  // Drop the oldest half; the console keeps the most recent output.
  const size_t drop = lines_.size() / 2;
  for (size_t k = 0; k < drop; ++k) bytes_ -= std::min(bytes_, lines_[k].text.size());
  lines_.erase(lines_.begin(), lines_.begin() + static_cast<long>(drop));
  wrapped_.clear();
  dirtyFrom_ = 0;
  dirty_ = true;
  top_ = 0;
}

void ScriptRunApp::wrapFrom(size_t first) {
  while (!wrapped_.empty() && wrapped_.back().line >= first) wrapped_.pop_back();
  const size_t cols = cols_ > 0 ? static_cast<size_t>(cols_) : 40;
  for (size_t l = first; l < lines_.size(); ++l) {
    const PString& text = lines_[l].text;
    if (text.empty()) {
      wrapped_.push_back(Row{static_cast<uint32_t>(l), 0, 0});
      continue;
    }
    size_t start = 0;
    while (start < text.size()) {
      size_t end = start;
      size_t count = 0;
      while (end < text.size() && count < cols) {
        end = utf8Next(text, end);
        ++count;
      }
      wrapped_.push_back(Row{static_cast<uint32_t>(l), static_cast<uint32_t>(start), static_cast<uint32_t>(end)});
      start = end;
    }
  }
}

PString ScriptRunApp::outputText(bool errorsOnly, size_t maxBytes) const {
  PString out;
  for (const Line& line : lines_) {
    if (errorsOnly && line.stream != SCRIPT_ERR) continue;
    out += line.text;
    if (line.closed) out += '\n';
  }
  if (out.size() > maxBytes) out.erase(0, out.size() - maxBytes);
  return out;
}

// ------------------------------------------------------------------ running

void ScriptRunApp::askInput(const PString& prompt) {
  prompt_ = prompt.empty() ? PString("Entrada do script") : prompt;
  // Trailing spaces and colons read badly as a title.
  while (!prompt_.empty() && (prompt_.back() == ' ' || prompt_.back() == ':')) prompt_.pop_back();
  if (prompt_.empty()) prompt_ = "Entrada do script";
  Keyboard::Options options;
  options.prompt = prompt_.c_str();
  options.maxBytes = 500;
  options.okLabel = "Enviar";
  keyboard_.open(options, [this](bool accepted, const String& text) { runner_->answer(accepted, text.c_str()); });
  services_->apps->push(&keyboard_);
}

void ScriptRunApp::tick() {
  if (phase_ != Phase::kRunning) return;
  PVector<ScriptRunner::Chunk> chunks;
  if (runner_->takeOutput(chunks)) {
    for (const ScriptRunner::Chunk& chunk : chunks) append(chunk.stream, chunk.text);
    invalidate();
  }
  PString prompt;
  if (runner_->takeInputRequest(prompt)) askInput(prompt);
  if (runner_->state() == ScriptRunner::State::kFinished) {
    // Output written just before the end.
    chunks.clear();
    if (runner_->takeOutput(chunks)) {
      for (const ScriptRunner::Chunk& chunk : chunks) append(chunk.stream, chunk.text);
    }
    result_ = runner_->result();
    elapsed_ = runner_->elapsedMs();
    runner_->finish();
    phase_ = Phase::kFinished;
    follow_ = true;
    invalidate();
    return;
  }
  // The elapsed time in the header.
  if (millis() - lastDraw_ >= 250) invalidate();
}

bool ScriptRunApp::animating() const { return phase_ == Phase::kRunning || sheet_.animating() || list_.animating(); }

// ------------------------------------------------------------------ actions

void ScriptRunApp::openActions() {
  sheet_.open(job_.name.c_str());
  sheet_.add(kRerun, Icon::kPlay, "Executar de novo", nullptr, theme::kAccent);
  if (job_.fromEditor || canOpenEditor()) {
    char detail[28] = "";
    if (result_.status == SCRIPT_ERROR && result_.error_line > 0) {
      snprintf(detail, sizeof(detail), "linha %d", result_.error_line);
    }
    sheet_.add(kOpenEditor, Icon::kEditor, job_.fromEditor ? "Voltar ao editor" : "Abrir no editor",
               detail[0] != '\0' ? detail : nullptr);
    if (result_.status == SCRIPT_ERROR) sheet_.add(kAskAi, Icon::kAi, "Pedir à IA para corrigir", "revisão antes de aplicar");
  } else if (job_.path.empty()) {
    sheet_.add(kSaveScript, Icon::kFolder, "Salvar script…", job_.lang == ScriptRunner::Lang::kPython ? "SCRIPTS/PYTHON" : "SCRIPTS/JAVASCRIPT");
  }
  if (!lines_.empty()) {
    sheet_.add(kSaveOutput, Icon::kSd, "Salvar saída no MicroSD");
    sheet_.add(kCopyOutput, Icon::kCode, "Copiar saída");
  }
  sheet_.add(kClose, Icon::kCross, "Fechar");
  invalidate();
}

void ScriptRunApp::runAction(int action) {
  switch (action) {
    case kRerun:
      start();
      return;
    case kOpenEditor: {
      const uint32_t line = result_.status == SCRIPT_ERROR && result_.error_line > 0 ? result_.error_line : 0;
      if (job_.fromEditor) {
        services_->editorApp->returnFromScript(line, nullptr);
        services_->apps->pop();
      } else {
        services_->editorApp->openFile(job_.path.c_str(), line);
        services_->apps->replace(services_->editorApp);
      }
      return;
    }
    case kAskAi:
      askAiToFix();
      return;
    case kSaveScript:
      saveScript();
      return;
    case kSaveOutput:
      saveOutput();
      return;
    case kCopyOutput:
      if (services_->clipboard != nullptr) {
        services_->clipboard->text = outputText(false, 16 * 1024);
        if (!services_->clipboard->text.empty() && services_->clipboard->text.back() == '\n') {
          services_->clipboard->text.pop_back();
        }
        services_->apps->toast("Saída copiada", theme::kGood);
      }
      return;
    case kClose:
      services_->apps->pop();
      return;
    default:
      return;
  }
}

void ScriptRunApp::saveOutput() {
  FileOps* ops = services_->files;
  if (ops == nullptr || !ops->available()) {
    services_->apps->toast("MicroSD indisponível", theme::kError);
    return;
  }
  const char* folder = !job_.folder.empty() && ScriptSandbox::usableFolder(job_.folder.c_str())
                           ? job_.folder.c_str()
                           : ScriptRunner::defaultFolder(job_.lang);
  PString name(job_.name);
  const size_t dot = name.rfind('.');
  if (dot != PString::npos && dot > 0) name.erase(dot);
  name += "-saida.txt";
  const PString unique = ops->uniqueName(folder, name.c_str());
  const PString path = paths::join(folder, unique.c_str());
  const PString text = outputText(false, kMaxConsoleBytes);
  if (!ops->writeText(path.c_str(), text.data(), text.size())) {
    services_->apps->toast("Falha ao gravar no MicroSD", theme::kError);
    return;
  }
  PString message("Salvo: ");
  message += unique;
  services_->apps->toast(message.c_str(), theme::kGood, 2400);
}

void ScriptRunApp::saveScript() {
  Keyboard::Options options;
  options.prompt = "Nome do script";
  options.initial = String(job_.name.c_str());
  options.maxBytes = 96;
  options.okLabel = "Salvar";
  keyboard_.open(options, [this](bool accepted, const String& text) {
    if (!accepted) return;
    PString name(text.c_str());
    ScriptRunner::Lang lang;
    if (!ScriptRunner::langForPath(name.c_str(), lang)) {
      name += '.';
      name += ScriptRunner::extension(job_.lang);
    }
    if (!paths::validName(name.c_str())) {
      services_->apps->toast("Nome inválido", theme::kError);
      return;
    }
    FileOps* ops = services_->files;
    const char* folder = ScriptRunner::defaultFolder(job_.lang);
    if (ops == nullptr || !ops->available()) {
      services_->apps->toast("MicroSD indisponível", theme::kError);
      return;
    }
    if (!ops->exists(folder)) ops->makeDirectory(folder);
    const PString unique = ops->uniqueName(folder, name.c_str());
    const PString path = paths::join(folder, unique.c_str());
    if (!ops->writeText(path.c_str(), job_.source.data(), job_.source.size())) {
      services_->apps->toast("Falha ao gravar no MicroSD", theme::kError);
      return;
    }
    job_.path = path;
    job_.folder.assign(folder);
    job_.name = unique;
    PString message("Salvo em ");
    message += unique;
    services_->apps->toast(message.c_str(), theme::kGood, 2400);
  });
  services_->apps->push(&keyboard_);
}

void ScriptRunApp::askAiToFix() {
  PString request("O script terminou com erro. Corrija o código para que ele funcione no T-Embed AI (");
  request += ScriptRunner::engineName(job_.lang);
  request += "). Erro: ";
  request += result_.error;
  if (result_.error_line > 0) {
    char line[24];
    snprintf(line, sizeof(line), " (linha %d)", result_.error_line);
    request += line;
  }
  const PString errors = outputText(true, 1200);
  if (!errors.empty()) {
    request += ".\nSaída de erro:\n";
    request += errors;
  }
  const uint32_t line = result_.error_line > 0 ? result_.error_line : 0;
  if (job_.fromEditor) {
    services_->editorApp->returnFromScript(line, request.c_str());
    services_->apps->pop();
  } else {
    services_->editorApp->openFile(job_.path.c_str(), line, request.c_str());
    services_->apps->replace(services_->editorApp);
  }
}

// ------------------------------------------------------------------ input

bool ScriptRunApp::handle(const InputEvent& event) {
  if (sheet_.isOpen()) {
    const int choice = sheet_.handle(event);
    if (choice >= 0) runAction(choice);
    invalidate();
    return true;
  }
  switch (phase_) {
    case Phase::kConfirm:
      if (list_.handle(event)) {
        invalidate();
        return true;
      }
      if (event.type == InputEventType::kPrimaryClick) {
        choose(rows_[list_.selected()]);
        return true;
      }
      return false;  // back closes without running
    case Phase::kRunning:
    case Phase::kFinished: {
      const bool running = phase_ == Phase::kRunning;
      if (event.type == InputEventType::kRotateClockwise || event.type == InputEventType::kRotateCounterClockwise) {
        const int16_t view = consoleRows(*services_->gfx);
        const size_t maxTop = wrapped_.size() > static_cast<size_t>(view) ? wrapped_.size() - view : 0;
        if (event.type == InputEventType::kRotateCounterClockwise) {
          if (top_ > 0) --top_;
          follow_ = false;
        } else {
          if (top_ < maxTop) ++top_;
          follow_ = top_ >= maxTop;
        }
        invalidate();
        return true;
      }
      if (running) {
        // Press, button or hold: stop now (the script cannot catch it).
        runner_->stop();
        services_->apps->toast("Parando o script…", theme::kWarning, 1200);
        return true;
      }
      if (event.type == InputEventType::kPrimaryClick || event.type == InputEventType::kPrimaryLongPress) {
        openActions();
        return true;
      }
      return false;  // back closes
    }
  }
  return false;
}

// ------------------------------------------------------------------ drawing

int16_t ScriptRunApp::consoleRows(Gfx& gfx) const {
  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  const int16_t height = theme::kContentHeight - kHeaderHeight - kFooterHeight - 4 -
                         (phase_ == Phase::kFinished && result_.status == SCRIPT_ERROR ? 16 : 0);
  return std::max<int16_t>(1, height / rowHeight);
}

void ScriptRunApp::draw(Gfx& gfx) {
  lastDraw_ = millis();
  gfx.canvas().fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  if (phase_ == Phase::kConfirm) {
    drawConfirm(gfx);
  } else {
    drawConsole(gfx);
  }
  sheet_.draw(gfx);
}

void ScriptRunApp::drawConfirm(Gfx& gfx) {
  const int16_t top = theme::kContentTop + 4;
  gfx.card(6, top, theme::kWidth - 12, kCardHeight, theme::kSurface, theme::kBorder, 6);
  gfx.icon(Icon::kPlay, 26, top + kCardHeight / 2, 20, theme::kAccent, theme::kSurface);
  gfx.textFit(job_.name.c_str(), 46, top + 5, theme::kWidth - 60, Font::kBold, theme::kText);
  char line[120];
  char size[16];
  formatKb(job_.source.size(), size, sizeof(size));
  if (job_.source.size() < 1024) snprintf(size, sizeof(size), "%u B", static_cast<unsigned>(job_.source.size()));
  if (job_.fromAi) {
    snprintf(line, sizeof(line), "Gerado pela IA: revise antes de executar · %s", ScriptRunner::langName(job_.lang));
    gfx.textFit(line, 46, top + 26, theme::kWidth - 60, Font::kSmall, theme::kWarning);
  } else {
    snprintf(line, sizeof(line), "%s · %u linha%s · %s", ScriptRunner::engineName(job_.lang),
             static_cast<unsigned>(sourceLines_), sourceLines_ == 1 ? "" : "s", size);
    gfx.textFit(line, 46, top + 26, theme::kWidth - 60, Font::kSmall, theme::kTextMuted);
  }
  const int16_t listTop = top + kCardHeight + 4;
  list_.draw(gfx, listTop, theme::kHeight - listTop,
             [this](uint16_t index, char* scratch, size_t n) { return confirmRow(index, scratch, n); });
}

void ScriptRunApp::drawConsole(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  // Header: state, time, memory.
  const int16_t hy = theme::kContentTop;
  c.fillRect(0, hy, theme::kWidth, kHeaderHeight, theme::kSurface);
  char state[64];
  char time[16];
  uint16_t color = theme::kAccent;
  if (phase_ == Phase::kRunning) {
    formatSeconds(runner_->elapsedMs(), time, sizeof(time));
    if (runner_->waitingInput()) {
      snprintf(state, sizeof(state), "Aguardando entrada · %s", time);
      color = theme::kInfo;
    } else {
      snprintf(state, sizeof(state), "Executando · %s", time);
    }
  } else {
    formatSeconds(elapsed_, time, sizeof(time));
    switch (result_.status) {
      case SCRIPT_OK:
        snprintf(state, sizeof(state), "Concluído em %s", time);
        color = theme::kGood;
        break;
      case SCRIPT_ERROR:
        if (result_.error_line > 0) {
          snprintf(state, sizeof(state), "Erro na linha %d", result_.error_line);
        } else {
          snprintf(state, sizeof(state), "Erro");
        }
        color = theme::kError;
        break;
      case SCRIPT_STOPPED:
        snprintf(state, sizeof(state), "Parado em %s", time);
        color = theme::kWarning;
        break;
      case SCRIPT_TIMEOUT:
        snprintf(state, sizeof(state), "Tempo máximo atingido (%s)", time);
        color = theme::kWarning;
        break;
      case SCRIPT_NO_MEMORY:
        snprintf(state, sizeof(state), "Sem memória para iniciar");
        color = theme::kError;
        break;
    }
  }
  c.fillCircle(12, hy + kHeaderHeight / 2, 4, color);
  gfx.textFit(state, 22, hy + 4, theme::kWidth - 110, Font::kSmall, theme::kText);
  char right[40];
  if (phase_ == Phase::kFinished && result_.heap_peak > 0) {
    char peak[16];
    formatKb(result_.heap_peak, peak, sizeof(peak));
    snprintf(right, sizeof(right), "pico %s", peak);
  } else {
    snprintf(right, sizeof(right), "%s", ScriptRunner::langName(job_.lang));
  }
  gfx.text(right, theme::kWidth - 8, hy + 4, Font::kSmall, theme::kTextMuted, TR_DATUM);

  // Console.
  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  const int16_t charWidth = std::max<int16_t>(1, gfx.advance(Font::kMono, 'M'));
  const int16_t cols = static_cast<int16_t>((theme::kWidth - 16) / charWidth);
  if (cols != cols_) {
    cols_ = cols;
    wrapped_.clear();
    dirtyFrom_ = 0;
    dirty_ = true;
  }
  if (dirty_) {
    wrapFrom(dirtyFrom_);
    dirty_ = false;
  }
  const int16_t view = consoleRows(gfx);
  const size_t maxTop = wrapped_.size() > static_cast<size_t>(view) ? wrapped_.size() - view : 0;
  if (follow_ || top_ > maxTop) top_ = maxTop;
  int16_t y = hy + kHeaderHeight + 3;
  if (wrapped_.empty()) {
    gfx.text(phase_ == Phase::kRunning ? "(sem saída ainda)" : "(o script não escreveu nada)", 8, y, Font::kSmall,
             theme::kTextFaint);
  }
  for (int16_t r = 0; r < view && top_ + r < wrapped_.size(); ++r) {
    const Row& row = wrapped_[top_ + r];
    const Line& line = lines_[row.line];
    if (row.end > row.start) {
      gfx.textN(line.text.data() + row.start, row.end - row.start, 8, y, Font::kMono,
                line.stream == SCRIPT_ERR ? kErrorText : theme::kText);
    }
    y += rowHeight;
  }
  if (wrapped_.size() > static_cast<size_t>(view)) {
    gfx.scrollbar(theme::kWidth - 4, hy + kHeaderHeight + 2, view * rowHeight,
                  static_cast<int32_t>(wrapped_.size()) * rowHeight, view * rowHeight,
                  static_cast<int32_t>(top_) * rowHeight);
  }

  // Error summary and hints.
  if (phase_ == Phase::kFinished && result_.status == SCRIPT_ERROR && result_.error[0] != '\0') {
    const int16_t ey = theme::kHeight - kFooterHeight - 16;
    c.fillRect(0, ey, theme::kWidth, 16, theme::rgb(0x3A, 0x18, 0x18));
    gfx.textFit(result_.error, 8, ey + 2, theme::kWidth - 16, Font::kSmall, kErrorText);
  }
  const char* hint = phase_ == Phase::kRunning ? "clique ou botão: parar · girar: rolar"
                                               : "clique: opções · girar: rolar · botão: fechar";
  gfx.text(hint, theme::kWidth / 2, theme::kHeight - kFooterHeight + 1, Font::kSmall, theme::kTextFaint, TC_DATUM);
}
