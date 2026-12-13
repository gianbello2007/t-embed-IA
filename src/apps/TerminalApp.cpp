#include "apps/TerminalApp.h"

#include <ctype.h>
#include <math.h>
#include <time.h>

#include "ai/AiConfig.h"
#include "ai/AiService.h"
#include "core/AppManager.h"
#include "hardware/Rgb.h"
#include "services/WiFiService.h"
#include "terminal/CommandLine.h"
#include "ui/Theme.h"

namespace {

constexpr int16_t kPromptHeight = 18;
constexpr int16_t kAreaTop = theme::kContentTop;
constexpr int16_t kAreaBottom = theme::kHeight - kPromptHeight;
constexpr int16_t kMargin = 6;
constexpr int16_t kTextWidth = theme::kWidth - 2 * kMargin - 4;
constexpr int16_t kAiIndent = 7;
constexpr size_t kMaxEntries = 160;
constexpr size_t kMaxHistory = 40;
constexpr const char* kHistoryFile = "/T-EMBED-AI/CONFIG/terminal-history.txt";

constexpr const char* kTerminalSystem =
    "Você é o agente de IA do T-Embed AI, um terminal de desenvolvimento portátil com tela de "
    "320x170 pixels operado por um encoder. Responda em português do Brasil, de forma direta e "
    "curta; prefira listas curtas a parágrafos longos. Quando escrever código, coloque cada arquivo "
    "em um bloco cercado por crases com a linguagem e um nome de arquivo na linha de abertura, por "
    "exemplo ```python ola.py, e escreva o arquivo completo. O usuário pode ver, salvar no MicroSD, "
    "abrir no editor, copiar e executar esses blocos. Python roda no aparelho em MicroPython 1.29 "
    "(sem pip, rede ou threads; módulos os, json, re, math, random, time, struct, collections e "
    "tembed para os LEDs) e JavaScript em QuickJS (sem Node.js, npm, require ou rede; há console, "
    "prompt, sleep, setTimeout, Promise e fs); scripts só leem e gravam a própria pasta. C++ não "
    "roda no aparelho. Quem executa é o usuário, com run <n>, depois de revisar; você não executa "
    "código, não acessa a internet, o MicroSD nem o computador do usuário: só conhece o que ele "
    "enviar. Nunca diga que executou, testou ou salvou algo. Para mexer em arquivos, sugira "
    "comandos do terminal do T-Embed: ls, cd, cat, mkdir, touch, mv, cp, rm, open, run.";

uint32_t nowSeconds() {
  const time_t now = time(nullptr);
  return now > 1700000000 ? static_cast<uint32_t>(now) : 0;
}

uint16_t colorOf(uint8_t kind) {
  switch (kind) {
    case 3:  // kError
      return theme::kError;
    case 4:  // kOk
      return theme::kGood;
    case 5:  // kMuted
      return theme::kTextMuted;
    case 6:  // kBlock
      return theme::kAccent;
    default:
      return theme::kText;
  }
}

}  // namespace

// ------------------------------------------------------------------ lifecycle

void TerminalApp::begin(AiConfig& config, AiService& ai, ConversationStore& store, FileOps& files) {
  config_ = &config;
  ai_ = &ai;
  store_ = &store;
  files_ = &files;
  job_.begin(files);
}

const char* TerminalApp::title() const {
  snprintf(title_, sizeof(title_), "%s", aiMode_ ? "Terminal · modo IA" : "Terminal");
  return title_;
}

void TerminalApp::onEnter() {
  actions_.attach(*services_);
  sheet_.close();
  if (!historyLoaded_) loadHistory();
  if (!welcomed_) {
    welcomed_ = true;
    printFormat(Kind::kOk, "T-Embed AI %s · terminal", T_EMBED_AI_VERSION);
    print(Kind::kMuted,
          "clique para digitar um comando, segure para o menu.\n'help' lista os comandos; 'ai <pergunta>' fala com a IA.");
  }
  scrollToEnd();
  scroll_ = scrollTarget_;
  invalidate();
}

void TerminalApp::onResume() {
  invalidate();
}

bool TerminalApp::animating() const {
  return streaming_ || job_.active() || sheet_.animating() || fabsf(scroll_ - scrollTarget_) > 0.5f;
}

// ------------------------------------------------------------------ output

void TerminalApp::print(Kind kind, const char* text) {
  entries_.emplace_back();
  Entry& entry = entries_.back();
  entry.kind = kind;
  entry.text.assign(text);
  // Trailing newlines would only add empty rows.
  while (!entry.text.empty() && entry.text.back() == '\n') entry.text.pop_back();
  layoutEntry(entry);
  entry.top = entries_.size() > 1 ? entries_[entries_.size() - 2].top + entries_[entries_.size() - 2].height : 0;
  trimEntries();
  if (follow_) scrollToEnd();
  invalidate();
}

void TerminalApp::printFormat(Kind kind, const char* format, ...) {
  char buffer[320];
  va_list args;
  va_start(args, format);
  vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  print(kind, buffer);
}

void TerminalApp::layoutEntry(Entry& entry) {
  Gfx& gfx = *services_->gfx;
  entry.rows.clear();
  if (entry.kind == Kind::kAi) {
    entry.rich.layout(gfx, entry.text.data(), entry.text.size(), kTextWidth - kAiIndent, true);
    entry.height = entry.rich.height() + 6;
    return;
  }
  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  char buffer[256];
  PString line;
  size_t position = 0;
  const PString& text = entry.text;
  while (true) {
    size_t end = text.find('\n', position);
    if (end == PString::npos) end = text.size();
    if (end == position) {
      entry.rows.push_back({static_cast<uint32_t>(position), 0});
    } else {
      line.assign(text, position, end - position);
      size_t offset = 0;
      while (offset < line.size()) {
        size_t used = gfx.wrapLine(line.c_str() + offset, Font::kMono, kTextWidth, buffer, sizeof(buffer));
        size_t drawn = strlen(buffer);
        if (used == 0) {
          used = utf8::length(static_cast<uint8_t>(line[offset]));
          drawn = used;
        }
        if (drawn > used) drawn = used;
        entry.rows.push_back({static_cast<uint32_t>(position + offset), static_cast<uint16_t>(drawn)});
        offset += used;
      }
    }
    if (end >= text.size()) break;
    position = end + 1;
  }
  entry.height = static_cast<int16_t>(entry.rows.size()) * rowHeight + 2;
  if (entry.kind == Kind::kCommand || entry.kind == Kind::kAsk) entry.height += 2;
}

void TerminalApp::relayout() {
  int16_t top = 0;
  for (Entry& entry : entries_) {
    entry.top = top;
    top += entry.height;
  }
}

void TerminalApp::trimEntries() {
  if (entries_.size() <= kMaxEntries) return;
  entries_.erase(entries_.begin(), entries_.begin() + (entries_.size() - kMaxEntries + 20));
  relayout();
  scroll_ = scrollTarget_ = max<int16_t>(0, contentHeight() - viewHeight());
}

int16_t TerminalApp::contentHeight() const {
  int16_t height = entries_.empty() ? 0 : entries_.back().top + entries_.back().height;
  if (streaming_) height += max<int16_t>(24, streamView_.height() + 18);
  if (job_.active()) height += 30;
  return height;
}

int16_t TerminalApp::viewHeight() const {
  return kAreaBottom - kAreaTop - 4;
}

void TerminalApp::scrollToEnd() {
  scrollTarget_ = max<int16_t>(0, contentHeight() - viewHeight());
  follow_ = true;
}

// ------------------------------------------------------------------ history

void TerminalApp::loadHistory() {
  historyLoaded_ = true;
  history_.clear();
  PString text;
  if (!files_->available() || !files_->readText(kHistoryFile, text, 8192)) return;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == PString::npos) end = text.size();
    if (end > start) history_.emplace_back(text, start, end - start);
    start = end + 1;
  }
  if (history_.size() > kMaxHistory) history_.erase(history_.begin(), history_.end() - kMaxHistory);
}

void TerminalApp::saveHistory() {
  if (!files_->available()) return;
  PString text;
  for (const PString& line : history_) {
    text += line;
    text += '\n';
  }
  files_->writeText(kHistoryFile, text.data(), text.size());
}

void TerminalApp::remember(const PString& line) {
  for (size_t i = 0; i < history_.size(); ++i) {
    if (history_[i] == line) {
      history_.erase(history_.begin() + i);
      break;
    }
  }
  history_.push_back(line);
  if (history_.size() > kMaxHistory) history_.erase(history_.begin());
  saveHistory();
}

// ------------------------------------------------------------------ input

void TerminalApp::openPrompt(bool question) {
  Keyboard::Options options;
  options.prompt = question ? "Pergunta para a IA" : "Comando";
  options.multiline = question;
  options.maxBytes = question ? 2000 : 400;
  options.okLabel = question ? "Enviar" : "Executar";
  keyboard_.open(options, [this, question](bool accepted, const String& text) {
    if (accepted) submit(text, question);
  });
  services_->apps->push(&keyboard_);
}

void TerminalApp::submit(const String& text, bool question) {
  PString line(text.c_str());
  while (!line.empty() && (line.back() == ' ' || line.back() == '\n')) line.pop_back();
  size_t lead = 0;
  while (lead < line.size() && (line[lead] == ' ' || line[lead] == '\n')) ++lead;
  line.erase(0, lead);
  if (line.empty()) return;
  if (question) {
    PString echo("ia> ");
    echo += line;
    print(Kind::kAsk, echo.c_str());
    askAi(line);
    return;
  }
  execute(line);
}

PString TerminalApp::resolve(const char* arg) const {
  return cmdline::resolve(cwd_.c_str(), arg);
}

const TerminalApp::Command* TerminalApp::find(const char* name) const {
  static const struct {
    const char* alias;
    const char* name;
  } kAliases[] = {{"?", "help"}, {"dir", "ls"}, {"ll", "ls"}, {"ask", "ai"}, {"type", "cat"},
                  {"del", "rm"}, {"ren", "mv"}, {"cls", "clear"}, {"md", "mkdir"},
                  {"py", "python"}, {"python3", "python"}, {"node", "js"}};
  for (const auto& alias : kAliases) {
    if (strcmp(alias.alias, name) == 0) {
      name = alias.name;
      break;
    }
  }
  for (size_t i = 0; i < kCommandCount; ++i) {
    if (strcmp(kCommands[i].name, name) == 0) return &kCommands[i];
  }
  return nullptr;
}

void TerminalApp::execute(const PString& input) {
  PString line = input;
  if (aiMode_) {
    if (line == "sair" || line == "exit" || line == "/sair" || line == "/exit") {
      aiMode_ = false;
      print(Kind::kOk, "modo IA desligado: de volta aos comandos.");
      return;
    }
    if (line[0] != '/') {
      PString echo("ia> ");
      echo += line;
      print(Kind::kAsk, echo.c_str());
      askAi(line);
      return;
    }
    line.erase(0, 1);
    if (line.empty()) return;
  }

  remember(line);
  PString echo("$ ");
  echo += line;
  print(Kind::kCommand, echo.c_str());

  PString scratch = line;
  char* argv[10] = {};
  const int argc = cmdline::tokenize(&scratch[0], argv, 10);
  if (argc < 0) {
    print(Kind::kError, "aspas sem fechamento");
    return;
  }
  if (argc == 0) return;
  for (char* c = argv[0]; *c != '\0'; ++c) *c = static_cast<char>(tolower(static_cast<unsigned char>(*c)));
  const Command* command = find(argv[0]);
  if (command == nullptr) {
    printFormat(Kind::kError, "comando desconhecido: %s", argv[0]);
    print(Kind::kMuted, "'help' lista os comandos; para perguntar à IA use: ai <pergunta>");
    return;
  }
  (this->*(command->run))(argc, argv, line.c_str());
}

bool TerminalApp::handle(const InputEvent& event) {
  const int chosen = sheet_.handle(event);
  if (chosen != Sheet::kIgnored) {
    if (chosen >= 0 || chosen == Sheet::kClosed) handleSheet(chosen);
    invalidate();
    return true;
  }

  const int16_t step = services_->gfx->height(Font::kMono) + 1;
  switch (event.type) {
    case InputEventType::kRotateClockwise:
    case InputEventType::kRotateCounterClockwise: {
      const uint32_t now = millis();
      const uint32_t gap = now - lastRotate_;
      lastRotate_ = now;
      const int16_t amount = step * (gap < 35 ? 5 : (gap < 80 ? 2 : 1));
      const int16_t maxScroll = max<int16_t>(0, contentHeight() - viewHeight());
      if (event.type == InputEventType::kRotateClockwise) {
        scrollTarget_ = min<float>(maxScroll, scrollTarget_ + amount);
      } else {
        scrollTarget_ = max<float>(0, scrollTarget_ - amount);
      }
      follow_ = scrollTarget_ >= maxScroll - 1;
      invalidate();
      return true;
    }
    case InputEventType::kPrimaryClick:
      openPrompt(aiMode_);
      return true;
    case InputEventType::kPrimaryLongPress:
      openMenu();
      return true;
    case InputEventType::kBackClick:
      if (streaming_) {
        ai_->cancel();
        print(Kind::kMuted, "cancelando…");
        return true;
      }
      if (job_.active()) {
        job_.cancel();
        return true;
      }
      if (aiMode_) {
        aiMode_ = false;
        print(Kind::kOk, "modo IA desligado: de volta aos comandos.");
        return true;
      }
      return false;
    default:
      return false;
  }
}

// ------------------------------------------------------------------ menu

void TerminalApp::openMenu() {
  sheetMode_ = SheetMode::kMenu;
  sheet_.open("Terminal");
  sheet_.add(kMenuType, Icon::kKeyboard, "Digitar comando");
  sheet_.add(kMenuAsk, Icon::kAi, "Perguntar à IA");
  if (!blocks_.empty()) {
    char detail[12];
    snprintf(detail, sizeof(detail), "%u", static_cast<unsigned>(blocks_.size()));
    sheet_.add(kMenuBlocks, Icon::kCode, "Blocos de código", detail, theme::kAccent);
  }
  sheet_.add(kMenuQuick, Icon::kTerminal, "Comandos rápidos");
  if (!history_.empty()) sheet_.add(kMenuRecent, Icon::kChevronRight, "Recentes");
  sheet_.add(kMenuAiMode, Icon::kChat, aiMode_ ? "Sair do modo IA" : "Modo IA",
             aiMode_ ? nullptr : "tudo vai para a IA");
  const PString here = cmdline::pretty(cwd_.c_str());
  sheet_.add(kMenuFiles, Icon::kFolder, "Abrir em Arquivos", here.c_str());
  if (!session_.messages.empty()) sheet_.add(kMenuNewSession, Icon::kPlus, "Nova sessão de IA");
  sheet_.add(kMenuClear, Icon::kTrash, "Limpar tela");
  sheet_.add(kMenuHelp, Icon::kInfo, "Ajuda");
  invalidate();
}

namespace {
const char* const kQuick[] = {"help",   "status",      "ls",      "tree",   "df",     "battery",
                              "wifi status", "ip",     "blocks",  "history", "mem",   "date"};
constexpr size_t kQuickCount = sizeof(kQuick) / sizeof(kQuick[0]);
}  // namespace

void TerminalApp::openQuick() {
  sheetMode_ = SheetMode::kQuick;
  sheet_.open("Comandos rápidos");
  for (size_t i = 0; i < kQuickCount; ++i) {
    char name[24];
    snprintf(name, sizeof(name), "%s", kQuick[i]);
    char* space = strchr(name, ' ');
    if (space != nullptr) *space = '\0';
    const Command* command = find(name);
    sheet_.add(kQuickBase + static_cast<int>(i), Icon::kTerminal, kQuick[i],
               command != nullptr ? command->module : nullptr);
  }
}

void TerminalApp::openRecent() {
  sheetMode_ = SheetMode::kRecent;
  sheet_.open("Recentes");
  const size_t count = std::min<size_t>(history_.size(), 14);
  for (size_t i = 0; i < count; ++i) {
    const size_t index = history_.size() - 1 - i;
    sheet_.add(kRecentBase + static_cast<int>(index), Icon::kChevronRight, history_[index].c_str());
  }
}

void TerminalApp::openBlocks() {
  sheetMode_ = SheetMode::kBlocks;
  sheet_.open("Blocos de código");
  const size_t count = std::min<size_t>(blocks_.size(), Sheet::kMaxItems);
  for (size_t i = 0; i < count; ++i) {
    const size_t index = blocks_.size() - 1 - i;
    const CodeBlock& block = blocks_[index];
    char title[40];
    const PString name = codeblocks::suggestedName(block, index + 1);
    snprintf(title, sizeof(title), "[%u] %s", static_cast<unsigned>(index + 1), name.c_str());
    char detail[28];
    snprintf(detail, sizeof(detail), "%u linha%s", static_cast<unsigned>(block.lines),
             block.lines == 1 ? "" : "s");
    sheet_.add(kBlockBase + static_cast<int>(index), Icon::kCode, title, detail);
  }
}

void TerminalApp::confirm(Pending action, const PString& path, const char* question) {
  pending_ = action;
  pendingPath_ = path;
  sheetMode_ = SheetMode::kConfirm;
  sheet_.open(question);
  sheet_.add(kConfirmYes, Icon::kTrash, "Apagar", paths::base(path.c_str()), theme::kError);
  sheet_.add(kConfirmNo, Icon::kCross, "Cancelar");
  invalidate();
}

void TerminalApp::handleSheet(int chosen) {
  const SheetMode mode = sheetMode_;
  if (chosen == Sheet::kClosed) {
    if (mode == SheetMode::kConfirm) {
      pending_ = Pending::kNone;
      print(Kind::kMuted, "cancelado");
    }
    return;
  }
  switch (mode) {
    case SheetMode::kMenu:
      switch (chosen) {
        case kMenuType:
          openPrompt(false);
          break;
        case kMenuAsk:
          openPrompt(true);
          break;
        case kMenuBlocks:
          openBlocks();
          break;
        case kMenuQuick:
          openQuick();
          break;
        case kMenuRecent:
          openRecent();
          break;
        case kMenuAiMode:
          execute(PString(aiMode_ ? "/sair" : "ai"));
          break;
        case kMenuFiles:
          execute(PString(aiMode_ ? "/files" : "files"));
          break;
        case kMenuNewSession:
          execute(PString(aiMode_ ? "/new" : "new"));
          break;
        case kMenuClear:
          entries_.clear();
          scroll_ = scrollTarget_ = 0;
          follow_ = true;
          break;
        case kMenuHelp:
          execute(PString(aiMode_ ? "/help" : "help"));
          break;
        default:
          break;
      }
      break;
    case SheetMode::kQuick:
      if (chosen >= kQuickBase && chosen < kQuickBase + static_cast<int>(kQuickCount)) {
        PString line(aiMode_ ? "/" : "");
        line += kQuick[chosen - kQuickBase];
        execute(line);
      }
      break;
    case SheetMode::kRecent:
      if (chosen >= kRecentBase && chosen < kRecentBase + static_cast<int>(history_.size())) {
        PString line(aiMode_ ? "/" : "");
        line += history_[chosen - kRecentBase];
        execute(line);
      }
      break;
    case SheetMode::kBlocks:
      if (chosen >= kBlockBase && chosen < kBlockBase + static_cast<int>(blocks_.size())) {
        viewBlock(static_cast<size_t>(chosen - kBlockBase));
      }
      break;
    case SheetMode::kConfirm: {
      const Pending action = pending_;
      pending_ = Pending::kNone;
      if (chosen != kConfirmYes) {
        print(Kind::kMuted, "cancelado");
        break;
      }
      if (action == Pending::kRemoveFile) {
        if (files_->removeFile(pendingPath_.c_str())) {
          printFormat(Kind::kOk, "apagado: %s", paths::base(pendingPath_.c_str()));
        } else {
          print(Kind::kError, "não foi possível apagar");
        }
      } else if (action == Pending::kRemoveTree) {
        if (job_.startDelete(pendingPath_.c_str())) {
          startJob("Apagando");
        } else {
          printFormat(Kind::kError, "não foi possível apagar: %s", job_.error());
        }
      }
      break;
    }
  }
}

// ------------------------------------------------------------------ AI

bool TerminalApp::ensureAiIdle() {
  if (streaming_) {
    print(Kind::kError, "aguarde a resposta atual (botão de usuário cancela)");
    return false;
  }
  if (ai_->busy()) {
    print(Kind::kError, "a IA está ocupada com outro pedido (chat ou editor)");
    return false;
  }
  return true;
}

void TerminalApp::askAi(const PString& prompt, const ChatAttachment* attachment) {
  if (!ensureAiIdle()) return;
  ChatMessage message;
  message.role = ChatRole::kUser;
  message.text = prompt;
  if (attachment != nullptr) message.attachments.push_back(*attachment);
  message.time = nowSeconds();
  const bool first = session_.messages.empty();
  if (first) {
    char id[40];
    ConversationStore::newId(id, sizeof(id));
    session_.id.assign(id);
    session_.created = message.time;
    PString title("Terminal · ");
    PString topic = prompt.empty() && attachment != nullptr ? attachment->name : prompt;
    for (char& c : topic) {
      if (c == '\n') c = ' ';
    }
    if (topic.size() > 40) {
      size_t cut = 40;
      while (cut > 0 && (static_cast<uint8_t>(topic[cut]) & 0xC0) == 0x80) --cut;
      topic.resize(cut);
      topic += "…";
    }
    title += topic;
    session_.title = title;
  }
  session_.messages.push_back(std::move(message));
  if (!ai_->startChat(session_, kTerminalSystem)) {
    printFormat(Kind::kError, "%s", ai_->reply().error.c_str());
    ai_->acknowledge();
    session_.messages.pop_back();
    if (first) session_.clear();
    return;
  }
  streaming_ = true;
  streamText_.clear();
  streamView_.clear();
  lastStreamLayout_ = 0;
  scrollToEnd();
  services_->rgb->setActivity(true, theme::kAccent);
  invalidate();
}

void TerminalApp::service() {
  if (streaming_) {
    const bool grew = ai_->takeText(streamText_) > 0;
    if (grew && millis() - lastStreamLayout_ > 90) {
      streamView_.layout(*services_->gfx, streamText_.data(), streamText_.size(), kTextWidth - kAiIndent, true);
      lastStreamLayout_ = millis();
      if (follow_) scrollToEnd();
      invalidate();
    }
    if (ai_->finished()) finishAi();
  }

  if (job_.active()) {
    job_.step(20);
    invalidate();
    if (!job_.active()) finishJob();
  }

  if (scanWatch_ && services_->wifi->state() != WiFiService::State::kScanning &&
      services_->wifi->scanCompletedAt() >= scanRequestedAt_ && millis() - scanRequestedAt_ > 50) {
    scanWatch_ = false;
    WiFiService& wifi = *services_->wifi;
    if (wifi.scanCount() == 0) {
      print(Kind::kMuted, "nenhuma rede encontrada");
    } else {
      PString list;
      for (uint8_t i = 0; i < wifi.scanCount(); ++i) {
        const WiFiService::ScanResult& result = wifi.scanResult(i);
        char line[80];
        snprintf(line, sizeof(line), "%4d dBm %s %s%s\n", static_cast<int>(result.rssi),
                 result.secure ? "*" : " ", result.ssid, result.known ? " (salva)" : "");
        list += line;
      }
      print(Kind::kOutput, list.c_str());
      print(Kind::kMuted, "* protegida · para conectar: wifi (abre as configurações)");
    }
  }
}

void TerminalApp::finishAi() {
  const AiReply& reply = ai_->reply();
  ChatMessage message;
  message.role = ChatRole::kAssistant;
  message.text = reply.text;
  message.provider.assign(AiConfig::providerSlug(ai_->jobProvider()));
  message.model = reply.model.empty() ? ai_->jobModel() : reply.model;
  message.inputTokens = reply.inputTokens;
  message.outputTokens = reply.outputTokens;
  message.time = nowSeconds();
  const bool cancelled = ai_->state() == AiService::State::kCancelled;
  if (!reply.error.empty()) {
    message.excluded = true;
    message.notice = reply.error;
  } else if (reply.refused) {
    message.excluded = true;
    message.notice = reply.notice;
  } else {
    message.blocks = reply.blocks;
    message.notice = reply.notice;
    if (message.text.empty()) message.excluded = true;
  }
  ai_->acknowledge();
  streaming_ = false;
  streamText_.clear();
  streamView_.clear();
  services_->rgb->setActivity(false, 0);

  if (!message.text.empty()) {
    entries_.emplace_back();
    Entry& entry = entries_.back();
    entry.kind = Kind::kAi;
    entry.text = message.text;
    layoutEntry(entry);
    entry.top = entries_.size() > 1 ? entries_[entries_.size() - 2].top + entries_[entries_.size() - 2].height : 0;
    trimEntries();
  }
  if (!reply.error.empty()) {
    printFormat(Kind::kError, "%s", cancelled ? "cancelado" : reply.error.c_str());
  } else if (reply.refused) {
    printFormat(Kind::kError, "recusado: %s", reply.notice.c_str());
  } else if (!message.text.empty()) {
    const size_t first = blocks_.size();
    codeblocks::extract(message.text.data(), message.text.size(), blocks_);
    for (size_t i = first; i < blocks_.size(); ++i) {
      const CodeBlock& block = blocks_[i];
      const PString name = codeblocks::suggestedName(block, i + 1);
      printFormat(Kind::kBlock, "[%u] %s · %u linha%s%s", static_cast<unsigned>(i + 1), name.c_str(),
                  static_cast<unsigned>(block.lines), block.lines == 1 ? "" : "s",
                  block.closed ? "" : " · incompleto");
    }
    if (blocks_.size() > first) {
      const unsigned n = static_cast<unsigned>(first + 1);
      printFormat(Kind::kMuted, "view %u · save %u · edit %u · run %u · copy %u · change %u <pedido>", n, n, n, n, n, n);
    }
    if (!reply.notice.empty()) printFormat(Kind::kMuted, "%s", reply.notice.c_str());
    printFormat(Kind::kMuted, "%s · %u+%u tokens", AiConfig::modelLabel(message.model.c_str()),
                static_cast<unsigned>(message.inputTokens), static_cast<unsigned>(message.outputTokens));
  }
  session_.messages.push_back(std::move(message));
  saveSession();
  if (follow_) scrollToEnd();
  if (services_->apps->top() != this) services_->apps->toast("Resposta do terminal pronta", theme::kGood);
  invalidate();
}

void TerminalApp::saveSession() {
  if (store_ == nullptr || !store_->available() || session_.messages.empty()) return;
  session_.updated = nowSeconds();
  store_->save(session_);
}

void TerminalApp::askAboutFile(const char* path, const char* task, const char* extra) {
  DirEntry info;
  if (!files_->stat(path, info)) {
    printFormat(Kind::kError, "não encontrado: %s", cmdline::pretty(path).c_str());
    return;
  }
  if (info.directory) {
    print(Kind::kError, "é uma pasta; para pastas use: organize <pasta>");
    return;
  }
  const char* mime = mimeForPath(path);
  const bool text = mime == nullptr || strncmp(mime, "text/", 5) == 0;
  if (text) {
    if (info.size == 0 || info.size > 64UL * 1024UL) {
      print(Kind::kError, "arquivos de texto: de 1 byte a 64 KB");
      return;
    }
    PString probe;
    files_->readText(path, probe, 512);
    if (memchr(probe.data(), 0, probe.size()) != nullptr) {
      print(Kind::kError, "arquivo binário: a IA só recebe texto, imagens e PDF");
      return;
    }
    if (mime == nullptr) mime = "text/plain";
  } else if (info.size == 0 || info.size > 4UL * 1024UL * 1024UL) {
    print(Kind::kError, "imagens e PDF: até 4 MB");
    return;
  }
  ChatAttachment attachment;
  attachment.path.assign(path);
  attachment.name.assign(paths::base(path));
  attachment.mime.assign(mime);
  attachment.size = info.size;
  PString prompt(task);
  if (extra != nullptr && *extra != '\0') {
    prompt += "\n\nObservação do usuário: ";
    prompt += extra;
  }
  printFormat(Kind::kMuted, "enviando %s (%u bytes) para a IA…", attachment.name.c_str(),
              static_cast<unsigned>(info.size));
  askAi(prompt, &attachment);
}

bool TerminalApp::blockArg(int argc, char* argv[], size_t& index) {
  if (blocks_.empty()) {
    print(Kind::kError, "nenhum bloco de código nesta sessão; peça um à IA (ai ...)");
    return false;
  }
  if (argc < 2) {
    printFormat(Kind::kError, "informe o número do bloco (1 a %u)", static_cast<unsigned>(blocks_.size()));
    return false;
  }
  char* end = nullptr;
  const long number = strtol(argv[1], &end, 10);
  if (end == argv[1] || *end != '\0' || number < 1 || static_cast<size_t>(number) > blocks_.size()) {
    printFormat(Kind::kError, "bloco inválido: use 1 a %u", static_cast<unsigned>(blocks_.size()));
    return false;
  }
  index = static_cast<size_t>(number - 1);
  return true;
}

void TerminalApp::viewBlock(size_t index) {
  viewer_.open(blocks_[index], index + 1, actions_, [this](size_t number) { askChange(number); });
  services_->apps->push(&viewer_);
}

void TerminalApp::askChange(size_t number) {
  Keyboard::Options options;
  char prompt[48];
  snprintf(prompt, sizeof(prompt), "O que mudar no bloco [%u]?", static_cast<unsigned>(number));
  options.prompt = prompt;
  options.multiline = true;
  options.maxBytes = 1500;
  options.okLabel = "Pedir";
  keyboard_.open(options, [this, number](bool accepted, const String& text) {
    if (!accepted || text.length() == 0) return;
    char line[24];
    snprintf(line, sizeof(line), "change %u ", static_cast<unsigned>(number));
    PString command(aiMode_ ? "/" : "");
    command += line;
    command += text.c_str();
    // Line breaks would end the command early; the request is free text.
    for (char& c : command) {
      if (c == '\n') c = ' ';
    }
    execute(command);
  });
  services_->apps->push(&keyboard_);
}

// ------------------------------------------------------------------ file jobs

void TerminalApp::startJob(const char* label) {
  snprintf(jobLabel_, sizeof(jobLabel_), "%s", label);
  if (follow_) scrollToEnd();
  invalidate();
}

void TerminalApp::finishJob() {
  char size[16];
  switch (job_.phase()) {
    case FileJob::Phase::kDone:
      switch (job_.kind()) {
        case FileJob::Kind::kCopy:
          printFormat(Kind::kOk, "copiado para %s", cmdline::pretty(job_.target().c_str()).c_str());
          break;
        case FileJob::Kind::kMove:
          printFormat(Kind::kOk, "movido para %s", cmdline::pretty(job_.target().c_str()).c_str());
          break;
        case FileJob::Kind::kDelete:
          printFormat(Kind::kOk, "apagado: %u arquivo(s), %u pasta(s)", static_cast<unsigned>(job_.filesTotal()),
                      static_cast<unsigned>(job_.foldersTotal()));
          break;
        case FileJob::Kind::kMeasure:
          cmdline::formatSize(job_.bytesTotal(), size, sizeof(size));
          printFormat(Kind::kOutput, "%s em %u arquivo(s) e %u pasta(s)", size,
                      static_cast<unsigned>(job_.filesTotal()), static_cast<unsigned>(job_.foldersTotal()));
          break;
        case FileJob::Kind::kSearch: {
          const PVector<PString>& results = job_.results();
          if (results.empty()) {
            print(Kind::kMuted, "nada encontrado");
            break;
          }
          PString list;
          for (const PString& path : results) {
            list += cmdline::pretty(path.c_str());
            list += '\n';
          }
          print(Kind::kOutput, list.c_str());
          printFormat(Kind::kMuted, "%u resultado(s)%s", static_cast<unsigned>(results.size()),
                      results.size() >= FileJob::kMaxResults ? " (limite)" : "");
          break;
        }
        default:
          break;
      }
      break;
    case FileJob::Phase::kCancelled:
      print(Kind::kMuted, "cancelado");
      break;
    case FileJob::Phase::kFailed:
      printFormat(Kind::kError, "%s", job_.error());
      break;
    default:
      break;
  }
  job_.reset();
  invalidate();
}

// ------------------------------------------------------------------ drawing

void TerminalApp::tick() {}

void TerminalApp::drawEntry(Gfx& gfx, const Entry& entry, int16_t y, int16_t clipTop, int16_t clipBottom) {
  TFT_eSprite& c = gfx.canvas();
  if (entry.kind == Kind::kAi) {
    const int16_t top = max<int16_t>(y + 1, clipTop);
    const int16_t bottom = min<int16_t>(y + entry.height - 4, clipBottom);
    if (bottom > top) c.fillRect(kMargin, top, 2, bottom - top, theme::kAccentDim);
    entry.rich.draw(gfx, kMargin + kAiIndent, y + 1, clipTop, clipBottom, theme::kText);
    return;
  }
  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  const bool prompt = entry.kind == Kind::kCommand || entry.kind == Kind::kAsk;
  int16_t rowY = y + (prompt ? 2 : 0);
  for (size_t r = 0; r < entry.rows.size(); ++r, rowY += rowHeight) {
    if (rowY + rowHeight <= clipTop || rowY >= clipBottom) continue;
    const Row& row = entry.rows[r];
    const char* text = entry.text.data() + row.start;
    size_t length = row.length;
    int16_t x = kMargin;
    if (prompt && r == 0) {
      const size_t marker = entry.kind == Kind::kCommand ? 2 : 4;  // "$ " / "ia> "
      const size_t n = std::min(marker, length);
      gfx.textN(text, n, x, rowY, Font::kMono, entry.kind == Kind::kCommand ? theme::kAccent : theme::kInfo);
      x += gfx.measure(text, n, Font::kMono);
      text += n;
      length -= n;
    }
    gfx.textN(text, length, x, rowY, Font::kMono, colorOf(static_cast<uint8_t>(entry.kind)));
  }
}

void TerminalApp::drawPrompt(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  const int16_t y = kAreaBottom;
  c.fillRect(0, y, theme::kWidth, kPromptHeight, theme::kSurface);
  c.drawFastHLine(0, y, theme::kWidth, theme::kBorder);
  PString prompt;
  uint16_t color = theme::kAccent;
  if (aiMode_) {
    prompt = "ia ›";
    color = theme::kInfo;
  } else {
    prompt = cmdline::pretty(cwd_.c_str());
    prompt += " $";
  }
  gfx.textFit(prompt.c_str(), kMargin, y + 3, 190, Font::kSmall, color);
  if (streaming_ || job_.active()) {
    gfx.spinner(theme::kWidth - 12, y + kPromptHeight / 2, 5, theme::kAccent, theme::kSurface);
    const char* label = streaming_ ? (streamText_.empty() ? "pensando" : "recebendo") : jobLabel_;
    gfx.text(label, theme::kWidth - 22, y + 3, Font::kSmall, theme::kTextMuted, TR_DATUM);
  } else {
    gfx.text(aiMode_ ? "clique: perguntar" : "clique: digitar", theme::kWidth - kMargin, y + 3, Font::kSmall,
             theme::kTextFaint, TR_DATUM);
  }
}

void TerminalApp::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  const uint32_t now = millis();
  const float dt = min(0.1f, (now - lastStep_) / 1000.0f);
  lastStep_ = now;
  scroll_ += (scrollTarget_ - scroll_) * min(1.0f, dt * 14.0f);
  if (fabsf(scrollTarget_ - scroll_) < 0.5f) scroll_ = scrollTarget_;

  c.fillRect(0, kAreaTop, theme::kWidth, kAreaBottom - kAreaTop, theme::kBackground);
  const int16_t clipTop = kAreaTop;
  const int16_t clipBottom = kAreaBottom;
  const int16_t origin = kAreaTop + 2 - static_cast<int16_t>(scroll_);
  for (const Entry& entry : entries_) {
    const int16_t y = origin + entry.top;
    if (y + entry.height < clipTop) continue;
    if (y >= clipBottom) break;
    drawEntry(gfx, entry, y, clipTop, clipBottom);
  }
  int16_t y = origin + (entries_.empty() ? 0 : entries_.back().top + entries_.back().height);
  if (streaming_) {
    if (streamText_.empty()) {
      for (uint8_t i = 0; i < 3; ++i) {
        const float phase = sinf(now / 160.0f - i * 0.9f);
        const int16_t dy = static_cast<int16_t>(phase > 0 ? -3 * phase : 0);
        const int16_t cy = y + 9 + dy;
        if (cy > clipTop && cy < clipBottom) {
          c.fillSmoothCircle(kMargin + 6 + i * 11, cy, 3, theme::kTextMuted, theme::kBackground);
        }
      }
    } else {
      const int16_t top = max<int16_t>(y + 1, clipTop);
      const int16_t bottom = min<int16_t>(y + streamView_.height(), clipBottom);
      if (bottom > top) c.fillRect(kMargin, top, 2, bottom - top, theme::kAccent);
      streamView_.draw(gfx, kMargin + kAiIndent, y + 1, clipTop, clipBottom, theme::kText);
    }
    y += max<int16_t>(24, streamView_.height() + 18);
  }
  if (job_.active() && y < clipBottom) {
    char line[64];
    snprintf(line, sizeof(line), "%s… %u/%u", jobLabel_, static_cast<unsigned>(job_.itemsDone()),
             static_cast<unsigned>(job_.itemsTotal()));
    if (y + 2 > clipTop) gfx.text(line, kMargin, y + 2, Font::kSmall, theme::kTextMuted);
    if (y + 20 > clipTop && y + 20 < clipBottom) {
      gfx.progress(kMargin, y + 18, kTextWidth, 4, job_.progress(), theme::kAccent, theme::kSurfaceHigh);
    }
  }
  gfx.scrollbar(theme::kWidth - 3, kAreaTop + 2, kAreaBottom - kAreaTop - 4, contentHeight(), viewHeight(),
                static_cast<int32_t>(scroll_));
  drawPrompt(gfx);
  sheet_.draw(gfx);
}
