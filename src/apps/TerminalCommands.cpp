// Built-in commands of the AI Terminal, grouped by module.  Each one reaches
// a feature that exists in this firmware; nothing here pretends to be a
// shell of the connected computer.
#include <ctype.h>
#include <esp_heap_caps.h>

#include "ai/AiConfig.h"
#include "ai/AiService.h"
#include "apps/ChatApp.h"
#include "apps/EditorApp.h"
#include "apps/FilesApp.h"
#include "apps/ScriptsApp.h"
#include "apps/SettingsApp.h"
#include "apps/TerminalApp.h"
#include "apps/UsbApp.h"
#include "core/AppManager.h"
#include "core/HealthMonitor.h"
#include "hardware/Battery.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"
#include "terminal/CommandLine.h"
#include "usb/UsbService.h"

// clang-format off
const TerminalApp::Command TerminalApp::kCommands[] = {
  // sistema
  {"help",     "sistema",  "help [comando]",            "lista os comandos ou explica um deles", &TerminalApp::cmdHelp},
  {"clear",    "sistema",  "clear",                     "limpa a tela", &TerminalApp::cmdClear},
  {"status",   "sistema",  "status",                    "resumo: memória, Wi-Fi, MicroSD, bateria e IA", &TerminalApp::cmdStatus},
  {"battery",  "sistema",  "battery",                   "carga, tensão, corrente e estado da bateria", &TerminalApp::cmdBattery},
  {"mem",      "sistema",  "mem",                       "memória interna e PSRAM livres", &TerminalApp::cmdMem},
  {"version",  "sistema",  "version",                   "versão do firmware", &TerminalApp::cmdVersion},
  {"uptime",   "sistema",  "uptime",                    "tempo desde que a placa ligou", &TerminalApp::cmdUptime},
  {"date",     "sistema",  "date",                      "data e hora (NTP)", &TerminalApp::cmdDate},
  {"history",  "sistema",  "history",                   "comandos recentes", &TerminalApp::cmdHistory},
  {"diag",     "sistema",  "diag [salvar]",             "relatório de diagnóstico (salvar: grava em LOGS no MicroSD)", &TerminalApp::cmdDiag},
  // rede
  {"wifi",     "rede",     "wifi [status|diag|scan|list|connect|disconnect]", "sem argumento abre as configurações de Wi-Fi", &TerminalApp::cmdWifi},
  {"ip",       "rede",     "ip",                        "endereço IP da placa", &TerminalApp::cmdIp},
  // arquivos
  {"pwd",      "arquivos", "pwd",                       "pasta atual", &TerminalApp::cmdPwd},
  {"cd",       "arquivos", "cd [pasta]",                "muda de pasta (~ é /T-EMBED-AI)", &TerminalApp::cmdCd},
  {"ls",       "arquivos", "ls [pasta]",                "lista pastas e arquivos", &TerminalApp::cmdLs},
  {"tree",     "arquivos", "tree [pasta]",              "árvore de pastas (3 níveis)", &TerminalApp::cmdTree},
  {"cat",      "arquivos", "cat [-n] <arquivo> [linhas]", "mostra um arquivo de texto", &TerminalApp::cmdCat},
  {"mkdir",    "arquivos", "mkdir <pasta>",             "cria uma pasta", &TerminalApp::cmdMkdir},
  {"touch",    "arquivos", "touch <arquivo>",           "cria um arquivo vazio", &TerminalApp::cmdTouch},
  {"rm",       "arquivos", "rm [-r] <caminho>",         "apaga (pede confirmação; -r para pastas)", &TerminalApp::cmdRm},
  {"mv",       "arquivos", "mv <origem> <destino>",     "renomeia ou move", &TerminalApp::cmdMv},
  {"cp",       "arquivos", "cp <origem> <pasta>",       "copia arquivo ou pasta para uma pasta", &TerminalApp::cmdCp},
  {"du",       "arquivos", "du [caminho]",              "tamanho total de uma pasta", &TerminalApp::cmdDu},
  {"df",       "arquivos", "df",                        "espaço livre no MicroSD", &TerminalApp::cmdDf},
  {"find",     "arquivos", "find <texto> [pasta]",      "busca arquivos pelo nome", &TerminalApp::cmdFind},
  {"open",     "arquivos", "open <caminho>",            "abre no editor (pasta: em Arquivos)", &TerminalApp::cmdOpen},
  // apps
  {"chat",     "apps",     "chat",                      "abre o Chat IA", &TerminalApp::cmdChat},
  {"files",    "apps",     "files [pasta]",             "abre o gerenciador de arquivos", &TerminalApp::cmdFiles},
  {"editor",   "apps",     "editor [arquivo]",          "abre o editor", &TerminalApp::cmdEditor},
  {"scripts",  "apps",     "scripts",                   "abre o app Scripts (Python e JavaScript)", &TerminalApp::cmdScripts},
  {"settings", "apps",     "settings",                  "abre as configurações", &TerminalApp::cmdSettings},
  {"system",   "apps",     "system",                    "abre o painel Sistema", &TerminalApp::cmdSystem},
  {"lab",      "apps",     "lab",                       "abre o Hardware Lab (testes da placa)", &TerminalApp::cmdLab},
  // ia
  {"ai",       "ia",       "ai [pergunta]",             "pergunta à IA; sem texto liga o modo IA", &TerminalApp::cmdAi},
  {"explain",  "ia",       "explain <arquivo> [nota]",  "a IA explica um arquivo (texto, imagem ou PDF)", &TerminalApp::cmdFileTask},
  {"fix",      "ia",       "fix <arquivo> [nota]",      "a IA corrige erros e devolve o arquivo", &TerminalApp::cmdFileTask},
  {"refactor", "ia",       "refactor <arquivo> [nota]", "a IA reorganiza o código sem mudar o comportamento", &TerminalApp::cmdFileTask},
  {"optimize", "ia",       "optimize <arquivo> [nota]", "a IA otimiza desempenho e memória", &TerminalApp::cmdFileTask},
  {"review",   "ia",       "review <arquivo> [nota]",   "a IA revisa e aponta problemas", &TerminalApp::cmdFileTask},
  {"log",      "ia",       "log <arquivo>",             "a IA analisa um log (até os últimos 32 KB)", &TerminalApp::cmdLog},
  {"organize", "ia",       "organize [pasta]",          "a IA sugere como organizar uma pasta", &TerminalApp::cmdOrganize},
  {"new",      "ia",       "new",                       "nova sessão de IA (esquece o contexto)", &TerminalApp::cmdNew},
  {"provider", "ia",       "provider [claude|gemini]",  "mostra ou troca o provedor", &TerminalApp::cmdProvider},
  {"model",    "ia",       "model",                     "modelo em uso", &TerminalApp::cmdModel},
  // código
  {"blocks",   "código",   "blocks",                    "blocos de código da sessão", &TerminalApp::cmdBlocks},
  {"view",     "código",   "view <n>",                  "mostra o bloco n", &TerminalApp::cmdView},
  {"save",     "código",   "save <n> [nome ou caminho]", "salva o bloco n no MicroSD", &TerminalApp::cmdSave},
  {"edit",     "código",   "edit <n>",                  "salva o bloco n e abre no editor", &TerminalApp::cmdEdit},
  {"copy",     "código",   "copy <n>",                  "copia o bloco n (cole no editor)", &TerminalApp::cmdCopy},
  {"change",   "código",   "change <n> <pedido>",       "pede à IA uma alteração no bloco n", &TerminalApp::cmdChange},
  // usb
  {"run",      "scripts",  "run <arquivo|n>",           "executa um script .py/.js ou o bloco n (com tela de confirmação)", &TerminalApp::cmdRun},
  {"python",   "scripts",  "python <arquivo|n>",        "executa um script Python no MicroPython (py, python3)", &TerminalApp::cmdRun},
  {"js",       "scripts",  "js <arquivo|n>",            "executa um script JavaScript no QuickJS (node)", &TerminalApp::cmdRun},

  {"usb",      "usb",      "usb [abrir|type <n>|type <arquivo>|send <arquivo>]", "estado do USB; digitar no computador ou enviar arquivo (sempre com confirmação na tela)", &TerminalApp::cmdUsb},
};
// clang-format on
const size_t TerminalApp::kCommandCount = sizeof(kCommands) / sizeof(kCommands[0]);

namespace {

constexpr const char* kExplain =
    "Explique de forma objetiva o que este arquivo faz, as partes principais e como usar.";
constexpr const char* kFix =
    "Encontre e corrija os erros deste arquivo. Liste os problemas em tópicos curtos e depois mostre "
    "o arquivo corrigido completo em um bloco de código com o mesmo nome de arquivo.";
constexpr const char* kRefactor =
    "Refatore este arquivo para ficar mais legível e organizado, sem mudar o comportamento. Mostre o "
    "arquivo completo em um bloco de código com o mesmo nome de arquivo e resuma as mudanças.";
constexpr const char* kOptimize =
    "Otimize este arquivo (desempenho e uso de memória) sem mudar o comportamento. Mostre o arquivo "
    "completo em um bloco de código com o mesmo nome de arquivo e explique os ganhos.";
constexpr const char* kReview =
    "Revise este arquivo: aponte bugs, riscos e melhorias em tópicos curtos, do mais importante para "
    "o menos importante. Não reescreva o arquivo inteiro.";
constexpr const char* kLogTask =
    "Analise este log: erros, causas prováveis e próximos passos, em tópicos curtos.";
constexpr const char* kOrganizeTask =
    "Sugira uma organização melhor para esta pasta do MicroSD do T-Embed AI. Você não tem acesso ao "
    "cartão: responda com a estrutura proposta e os comandos do terminal do T-Embed (mkdir, mv) que eu "
    "posso digitar para chegar nela, um por linha. Não proponha apagar nada.";

constexpr size_t kLogTail = 32UL * 1024UL;
constexpr size_t kTreeMaxEntries = 160;

void formatDuration(uint32_t seconds, char* out, size_t size) {
  const uint32_t days = seconds / 86400;
  const uint32_t hours = (seconds % 86400) / 3600;
  const uint32_t minutes = (seconds % 3600) / 60;
  if (days > 0) {
    snprintf(out, size, "%ud %uh %umin", static_cast<unsigned>(days), static_cast<unsigned>(hours),
             static_cast<unsigned>(minutes));
  } else if (hours > 0) {
    snprintf(out, size, "%uh %umin", static_cast<unsigned>(hours), static_cast<unsigned>(minutes));
  } else {
    snprintf(out, size, "%umin %us", static_cast<unsigned>(minutes), static_cast<unsigned>(seconds % 60));
  }
}

// Appends an indented tree of `directory` (folders first) to `out`.
void buildTree(FileOps& files, const char* directory, const PString& indent, uint8_t depth,
               PString& out, size_t& count) {
  PVector<DirEntry> entries;
  if (!files.list(directory, entries, SortMode::kName, 200)) return;
  for (size_t i = 0; i < entries.size(); ++i) {
    if (count >= kTreeMaxEntries) return;
    const DirEntry& entry = entries[i];
    const bool last = i + 1 == entries.size();
    out += indent;
    out += last ? "└─ " : "├─ ";
    out += entry.name;
    if (entry.directory) out += '/';
    out += '\n';
    ++count;
    if (entry.directory && depth > 1) {
      PString child = indent;
      child += last ? "   " : "│  ";
      const PString path = paths::join(directory, entry.name.c_str());
      buildTree(files, path.c_str(), child, depth - 1, out, count);
    }
  }
}

bool isDirectory(FileOps& files, const PString& path) {
  if (path == "/") return true;
  DirEntry info;
  return files.stat(path.c_str(), info) && info.directory;
}

}  // namespace

// ------------------------------------------------------------------ sistema

void TerminalApp::cmdHelp(int argc, char* argv[], const char*) {
  if (argc >= 2) {
    const Command* command = find(argv[1]);
    if (command == nullptr) {
      printFormat(Kind::kError, "comando desconhecido: %s", argv[1]);
      return;
    }
    printFormat(Kind::kOutput, "%s\n  %s (%s)", command->usage, command->help, command->module);
    return;
  }
  PString text;
  const char* module = nullptr;
  for (size_t i = 0; i < kCommandCount; ++i) {
    const Command& command = kCommands[i];
    if (module == nullptr || strcmp(module, command.module) != 0) {
      if (module != nullptr) text += '\n';
      module = command.module;
      text += module;
      text += ":";
    }
    text += ' ';
    text += command.name;
  }
  print(Kind::kOutput, text.c_str());
  print(Kind::kMuted, "help <comando> explica um comando · caminhos com espaço vão entre aspas");
}

void TerminalApp::cmdClear(int, char**, const char*) {
  entries_.clear();
  scroll_ = scrollTarget_ = 0;
  follow_ = true;
  invalidate();
}

void TerminalApp::cmdStatus(int, char**, const char*) {
  char uptime[32];
  formatDuration(millis() / 1000, uptime, sizeof(uptime));
  PString text;
  char line[128];
  snprintf(line, sizeof(line), "T-Embed AI %s · ligado há %s\n", T_EMBED_AI_VERSION, uptime);
  text += line;
  snprintf(line, sizeof(line), "memória: %u KB livres · PSRAM %u KB livres\n",
           static_cast<unsigned>(ESP.getFreeHeap() / 1024),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  text += line;
  WiFiService& wifi = *services_->wifi;
  if (wifi.connected()) {
    snprintf(line, sizeof(line), "Wi-Fi: %s · %s · %d dBm\n", wifi.currentSsid(), wifi.ipAddress().c_str(),
             static_cast<int>(wifi.rssi()));
  } else {
    snprintf(line, sizeof(line), "Wi-Fi: %s\n", wifi.stateLabel());
  }
  text += line;
  if (wifi.dropCount() > 0 || (!wifi.connected() && wifi.lastReason() != 0)) {
    snprintf(line, sizeof(line), "Wi-Fi: %u queda(s) desde o boot · último motivo: %s\n",
             static_cast<unsigned>(wifi.dropCount()), wifi::reasonLabel(wifi.lastReason()));
    text += line;
  }
  if (files_->available()) {
    char free[16];
    cmdline::formatSize(files_->freeBytes(), free, sizeof(free));
    snprintf(line, sizeof(line), "MicroSD: %s livres\n", free);
  } else {
    snprintf(line, sizeof(line), "MicroSD: ausente\n");
  }
  text += line;
  const Battery::Reading& battery = services_->battery->reading();
  if (battery.gaugePresent && battery.valid) {
    snprintf(line, sizeof(line), "bateria: %u%% · %s\n", battery.percent, Battery::chargeLabel(battery.charge));
  } else {
    snprintf(line, sizeof(line), "bateria: sem leitura\n");
  }
  text += line;
  const AiProviderId provider = config_->prefs().provider;
  snprintf(line, sizeof(line), "IA: %s · %s · chave %s", AiConfig::providerName(provider),
           AiConfig::modelLabel(config_->model(provider)), config_->hasKey(provider) ? "configurada" : "ausente");
  text += line;
  print(Kind::kOutput, text.c_str());
}

void TerminalApp::cmdBattery(int, char**, const char*) {
  const Battery::Reading& r = services_->battery->reading();
  if (!r.gaugePresent) {
    print(Kind::kError, "medidor de bateria (BQ27220) não encontrado");
    return;
  }
  if (!r.valid) {
    print(Kind::kError, "medidor encontrado, mas a última leitura falhou");
    return;
  }
  PString text;
  char line[96];
  snprintf(line, sizeof(line), "carga: %u%% · %u mV · %d mA\n", r.percent, r.millivolts, r.milliamps);
  text += line;
  snprintf(line, sizeof(line), "estado: %s%s\n", Battery::chargeLabel(r.charge), r.usbPower ? " · USB ligado" : "");
  text += line;
  snprintf(line, sizeof(line), "capacidade: %u de %u mAh · saúde %u%% · %.1f °C", r.remainingMah, r.fullMah,
           r.healthPercent, static_cast<double>(r.temperatureC));
  text += line;
  if (r.milliamps < 0 && r.minutesToEmpty != Battery::kNotAvailable) {
    snprintf(line, sizeof(line), "\nacaba em cerca de %uh%02u", r.minutesToEmpty / 60, r.minutesToEmpty % 60);
    text += line;
  } else if (r.milliamps > 0 && r.minutesToFull != Battery::kNotAvailable) {
    snprintf(line, sizeof(line), "\ncarga completa em cerca de %uh%02u", r.minutesToFull / 60, r.minutesToFull % 60);
    text += line;
  }
  print(Kind::kOutput, text.c_str());
}

void TerminalApp::cmdMem(int, char**, const char*) {
  printFormat(Kind::kOutput,
              "interna: %u KB livres de %u KB (mínimo %u KB, maior bloco %u KB)\nPSRAM: %u KB livres de %u KB",
              static_cast<unsigned>(ESP.getFreeHeap() / 1024), static_cast<unsigned>(ESP.getHeapSize() / 1024),
              static_cast<unsigned>(ESP.getMinFreeHeap() / 1024),
              static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
              static_cast<unsigned>(ESP.getFreePsram() / 1024), static_cast<unsigned>(ESP.getPsramSize() / 1024));
}

void TerminalApp::cmdVersion(int, char**, const char*) {
  printFormat(Kind::kOutput, "T-Embed AI %s (compilado em %s)", T_EMBED_AI_VERSION, __DATE__);
}

void TerminalApp::cmdUptime(int, char**, const char*) {
  char text[32];
  formatDuration(millis() / 1000, text, sizeof(text));
  printFormat(Kind::kOutput, "ligado há %s", text);
}

void TerminalApp::cmdDate(int, char**, const char*) {
  TimeService& clock = *services_->clock;
  if (!clock.valid()) {
    print(Kind::kError, "relógio ainda não sincronizado (precisa de Wi-Fi)");
    return;
  }
  char date[48];
  char time[16];
  clock.formatDate(date, sizeof(date));
  clock.formatTime(time, sizeof(time));
  printFormat(Kind::kOutput, "%s · %s", date, time);
}

void TerminalApp::cmdHistory(int, char**, const char*) {
  if (history_.empty()) {
    print(Kind::kMuted, "nenhum comando ainda");
    return;
  }
  PString text;
  const size_t first = history_.size() > 20 ? history_.size() - 20 : 0;
  for (size_t i = first; i < history_.size(); ++i) {
    char number[8];
    snprintf(number, sizeof(number), "%3u  ", static_cast<unsigned>(i + 1));
    text += number;
    text += history_[i];
    text += '\n';
  }
  print(Kind::kOutput, text.c_str());
}

// ------------------------------------------------------------------ rede

void TerminalApp::cmdWifi(int argc, char* argv[], const char*) {
  WiFiService& wifi = *services_->wifi;
  if (argc < 2) {
    if (services_->settingsApp == nullptr) return;
    services_->settingsApp->openWifiNext();
    services_->apps->push(services_->settingsApp);
    return;
  }
  const char* sub = argv[1];
  if (strcmp(sub, "status") == 0) {
    if (wifi.connected()) {
      printFormat(Kind::kOutput, "conectado a %s\nIP %s · sinal %d dBm", wifi.currentSsid(),
                  wifi.ipAddress().c_str(), static_cast<int>(wifi.rssi()));
    } else {
      printFormat(Kind::kOutput, "%s · %u rede(s) salva(s)", wifi.stateLabel(),
                  static_cast<unsigned>(wifi.knownCount()));
    }
  } else if (strcmp(sub, "diag") == 0) {
    char text[768];
    wifi.formatDiag(text, sizeof(text), true);
    print(Kind::kOutput, text);
  } else if (strcmp(sub, "scan") == 0) {
    scanRequestedAt_ = millis();
    scanWatch_ = true;
    wifi.requestScan();
    print(Kind::kMuted, "procurando redes…");
  } else if (strcmp(sub, "list") == 0) {
    if (wifi.knownCount() == 0) {
      print(Kind::kMuted, "nenhuma rede salva; use 'wifi' para configurar");
      return;
    }
    PString text;
    for (uint8_t i = 0; i < wifi.knownCount(); ++i) {
      text += wifi.knownSsid(i);
      text += '\n';
    }
    print(Kind::kOutput, text.c_str());
  } else if (strcmp(sub, "connect") == 0) {
    if (!wifi.configured()) {
      print(Kind::kError, "nenhuma rede salva; use 'wifi' para configurar");
      return;
    }
    wifi.connectNow();
    print(Kind::kOk, "conectando…");
  } else if (strcmp(sub, "disconnect") == 0) {
    wifi.disconnect();
    print(Kind::kOk, "Wi-Fi desligado até 'wifi connect' ou reinício");
  } else {
    print(Kind::kError, "uso: wifi [status|diag|scan|list|connect|disconnect]");
  }
}

void TerminalApp::cmdIp(int, char**, const char*) {
  WiFiService& wifi = *services_->wifi;
  if (!wifi.connected()) {
    print(Kind::kError, "sem conexão Wi-Fi");
    return;
  }
  printFormat(Kind::kOutput, "%s", wifi.ipAddress().c_str());
}

// ------------------------------------------------------------------ arquivos

void TerminalApp::cmdPwd(int, char**, const char*) {
  printFormat(Kind::kOutput, "%s", cwd_.c_str());
}

void TerminalApp::cmdCd(int argc, char* argv[], const char*) {
  const PString target = resolve(argc >= 2 ? argv[1] : "~");
  if (!files_->available()) {
    print(Kind::kError, "MicroSD indisponível");
    return;
  }
  if (!isDirectory(*files_, target)) {
    printFormat(Kind::kError, "pasta não encontrada: %s", cmdline::pretty(target.c_str()).c_str());
    return;
  }
  cwd_ = target;
  invalidate();
}

void TerminalApp::cmdLs(int argc, char* argv[], const char*) {
  // Options such as -l or -a are accepted and ignored: sizes are always shown.
  const char* where = "";
  for (int i = 1; i < argc; ++i) {
    if (argv[i][0] != '-') where = argv[i];
  }
  const PString target = resolve(where);
  if (!files_->available()) {
    print(Kind::kError, "MicroSD indisponível");
    return;
  }
  PVector<DirEntry> entries;
  if (!files_->list(target.c_str(), entries, SortMode::kName, 200)) {
    printFormat(Kind::kError, "não foi possível listar %s", cmdline::pretty(target.c_str()).c_str());
    return;
  }
  if (entries.empty()) {
    print(Kind::kMuted, "(vazia)");
    return;
  }
  Gfx& gfx = *services_->gfx;
  const int16_t charWidth = max<int16_t>(1, gfx.advance(Font::kMono, 'M'));
  const size_t columns = static_cast<size_t>(max<int16_t>(20, (theme::kWidth - 16) / charWidth));
  const size_t nameColumns = columns - 9;
  PString text;
  unsigned folders = 0;
  unsigned filesCount = 0;
  for (const DirEntry& entry : entries) {
    PString name = entry.name;
    if (entry.directory) name += '/';
    size_t chars = utf8::count(name.c_str());
    if (chars > nameColumns) {
      // Cut by characters, keeping whole UTF-8 sequences.
      size_t keep = 0;
      size_t bytes = 0;
      while (bytes < name.size() && keep + 1 < nameColumns) {
        bytes += utf8::length(static_cast<uint8_t>(name[bytes]));
        ++keep;
      }
      name.resize(std::min(bytes, name.size()));
      name += "…";
      chars = keep + 1;
    }
    text += name;
    if (entry.directory) {
      ++folders;
    } else {
      ++filesCount;
      char size[16];
      cmdline::formatSize(entry.size, size, sizeof(size));
      const size_t pad = columns > chars + strlen(size) ? columns - chars - strlen(size) : 1;
      text.append(pad, ' ');
      text += size;
    }
    text += '\n';
  }
  print(Kind::kOutput, text.c_str());
  printFormat(Kind::kMuted, "%u pasta(s), %u arquivo(s)%s", folders, filesCount,
              entries.size() >= 200 ? " (mostrando 200)" : "");
}

void TerminalApp::cmdTree(int argc, char* argv[], const char*) {
  const PString target = resolve(argc >= 2 ? argv[1] : "");
  if (!files_->available() || !isDirectory(*files_, target)) {
    printFormat(Kind::kError, "pasta não encontrada: %s", cmdline::pretty(target.c_str()).c_str());
    return;
  }
  PString text = cmdline::pretty(target.c_str());
  text += '\n';
  size_t count = 0;
  buildTree(*files_, target.c_str(), PString(), 3, text, count);
  print(Kind::kOutput, text.c_str());
  if (count >= kTreeMaxEntries) printFormat(Kind::kMuted, "(cortado em %u itens)", static_cast<unsigned>(count));
}

void TerminalApp::cmdCat(int argc, char* argv[], const char*) {
  bool numbers = false;
  int arg = 1;
  if (arg < argc && strcmp(argv[arg], "-n") == 0) {
    numbers = true;
    ++arg;
  }
  if (arg >= argc) {
    print(Kind::kError, "uso: cat [-n] <arquivo> [linhas]");
    return;
  }
  const PString path = resolve(argv[arg]);
  const long maxLines = arg + 1 < argc ? strtol(argv[arg + 1], nullptr, 10) : 60;
  DirEntry info;
  if (!files_->stat(path.c_str(), info)) {
    printFormat(Kind::kError, "não encontrado: %s", cmdline::pretty(path.c_str()).c_str());
    return;
  }
  if (info.directory) {
    print(Kind::kError, "é uma pasta; use ls");
    return;
  }
  PString content;
  if (!files_->readText(path.c_str(), content, 8192)) {
    print(Kind::kError, "não foi possível ler o arquivo");
    return;
  }
  if (memchr(content.data(), 0, content.size()) != nullptr) {
    print(Kind::kError, "arquivo binário: não dá para mostrar como texto");
    return;
  }
  PString text;
  long line = 0;
  size_t start = 0;
  const long limit = maxLines > 0 ? maxLines : 60;
  while (start < content.size() && line < limit) {
    size_t end = content.find('\n', start);
    if (end == PString::npos) end = content.size();
    ++line;
    if (numbers) {
      char number[10];
      snprintf(number, sizeof(number), "%4ld ", line);
      text += number;
    }
    text.append(content, start, end - start);
    if (!text.empty() && text.back() == '\r') text.pop_back();
    text += '\n';
    start = end + 1;
  }
  if (text.empty()) text = "(vazio)";
  print(Kind::kOutput, text.c_str());
  if (start < content.size() || info.size > content.size()) {
    printFormat(Kind::kMuted, "… %u bytes no total; veja tudo com: open %s", static_cast<unsigned>(info.size),
                paths::base(path.c_str()));
  }
}

void TerminalApp::cmdMkdir(int argc, char* argv[], const char*) {
  if (argc < 2) {
    print(Kind::kError, "uso: mkdir <pasta>");
    return;
  }
  const PString path = resolve(argv[1]);
  if (!paths::validName(paths::base(path.c_str()))) {
    print(Kind::kError, "nome inválido");
    return;
  }
  if (files_->exists(path.c_str())) {
    print(Kind::kError, "já existe");
    return;
  }
  if (files_->makeDirectory(path.c_str())) {
    printFormat(Kind::kOk, "pasta criada: %s", cmdline::pretty(path.c_str()).c_str());
  } else {
    print(Kind::kError, "não foi possível criar a pasta");
  }
}

void TerminalApp::cmdTouch(int argc, char* argv[], const char*) {
  if (argc < 2) {
    print(Kind::kError, "uso: touch <arquivo>");
    return;
  }
  const PString path = resolve(argv[1]);
  if (!paths::validName(paths::base(path.c_str()))) {
    print(Kind::kError, "nome inválido");
    return;
  }
  if (files_->exists(path.c_str())) {
    print(Kind::kMuted, "já existe (nada mudou)");
    return;
  }
  if (files_->createFile(path.c_str(), "")) {
    printFormat(Kind::kOk, "criado: %s", cmdline::pretty(path.c_str()).c_str());
  } else {
    print(Kind::kError, "não foi possível criar o arquivo");
  }
}

void TerminalApp::cmdRm(int argc, char* argv[], const char*) {
  bool recursive = false;
  int arg = 1;
  if (arg < argc && strcmp(argv[arg], "-r") == 0) {
    recursive = true;
    ++arg;
  }
  if (arg >= argc) {
    print(Kind::kError, "uso: rm [-r] <caminho>");
    return;
  }
  if (job_.active()) {
    print(Kind::kError, "aguarde a operação em andamento");
    return;
  }
  const PString path = resolve(argv[arg]);
  if (files_->isProtected(path.c_str())) {
    print(Kind::kError, "pasta do sistema: não pode ser apagada");
    return;
  }
  DirEntry info;
  if (!files_->stat(path.c_str(), info)) {
    printFormat(Kind::kError, "não encontrado: %s", cmdline::pretty(path.c_str()).c_str());
    return;
  }
  if (info.directory && !recursive) {
    print(Kind::kError, "é uma pasta: use rm -r");
    return;
  }
  char question[64];
  snprintf(question, sizeof(question), "Apagar %s?", info.directory ? "a pasta e tudo dentro" : "o arquivo");
  confirm(info.directory ? Pending::kRemoveTree : Pending::kRemoveFile, path, question);
}

void TerminalApp::cmdMv(int argc, char* argv[], const char*) {
  if (argc < 3) {
    print(Kind::kError, "uso: mv <origem> <destino>");
    return;
  }
  const PString from = resolve(argv[1]);
  PString to = resolve(argv[2]);
  if (files_->isProtected(from.c_str())) {
    print(Kind::kError, "pasta do sistema: não pode ser movida");
    return;
  }
  if (!files_->exists(from.c_str())) {
    printFormat(Kind::kError, "não encontrado: %s", cmdline::pretty(from.c_str()).c_str());
    return;
  }
  if (isDirectory(*files_, to)) to = paths::join(to.c_str(), paths::base(from.c_str()));
  if (paths::within(to.c_str(), from.c_str())) {
    print(Kind::kError, "não dá para mover uma pasta para dentro dela mesma");
    return;
  }
  if (!paths::validName(paths::base(to.c_str()))) {
    print(Kind::kError, "nome inválido");
    return;
  }
  if (files_->exists(to.c_str())) {
    printFormat(Kind::kError, "já existe: %s", cmdline::pretty(to.c_str()).c_str());
    return;
  }
  if (files_->rename(from.c_str(), to.c_str())) {
    printFormat(Kind::kOk, "%s → %s", cmdline::pretty(from.c_str()).c_str(), cmdline::pretty(to.c_str()).c_str());
  } else {
    print(Kind::kError, "não foi possível mover");
  }
}

void TerminalApp::cmdCp(int argc, char* argv[], const char*) {
  if (argc < 3) {
    print(Kind::kError, "uso: cp <origem> <pasta>");
    return;
  }
  if (job_.active()) {
    print(Kind::kError, "aguarde a operação em andamento");
    return;
  }
  const PString from = resolve(argv[1]);
  const PString to = resolve(argv[2]);
  if (!files_->exists(from.c_str())) {
    printFormat(Kind::kError, "não encontrado: %s", cmdline::pretty(from.c_str()).c_str());
    return;
  }
  if (!isDirectory(*files_, to)) {
    print(Kind::kError, "o destino precisa ser uma pasta (o nome é mantido; repetido ganha \" (2)\")");
    return;
  }
  if (job_.startCopy(from.c_str(), to.c_str())) {
    startJob("Copiando");
  } else {
    printFormat(Kind::kError, "%s", job_.error());
  }
}

void TerminalApp::cmdDu(int argc, char* argv[], const char*) {
  if (job_.active()) {
    print(Kind::kError, "aguarde a operação em andamento");
    return;
  }
  const PString path = resolve(argc >= 2 ? argv[1] : "");
  if (job_.startMeasure(path.c_str())) {
    startJob("Medindo");
  } else {
    printFormat(Kind::kError, "%s", job_.error());
  }
}

void TerminalApp::cmdDf(int, char**, const char*) {
  if (!files_->available()) {
    print(Kind::kError, "MicroSD indisponível");
    return;
  }
  char free[16];
  char total[16];
  cmdline::formatSize(files_->freeBytes(), free, sizeof(free));
  cmdline::formatSize(files_->totalBytes(), total, sizeof(total));
  printFormat(Kind::kOutput, "MicroSD: %s livres de %s", free, total);
}

void TerminalApp::cmdFind(int argc, char* argv[], const char*) {
  if (argc < 2) {
    print(Kind::kError, "uso: find <texto> [pasta]");
    return;
  }
  if (job_.active()) {
    print(Kind::kError, "aguarde a operação em andamento");
    return;
  }
  const PString root = resolve(argc >= 3 ? argv[2] : "");
  if (job_.startSearch(root.c_str(), argv[1])) {
    startJob("Buscando");
  } else {
    printFormat(Kind::kError, "%s", job_.error());
  }
}

void TerminalApp::cmdOpen(int argc, char* argv[], const char*) {
  if (argc < 2) {
    print(Kind::kError, "uso: open <caminho>");
    return;
  }
  const PString path = resolve(argv[1]);
  DirEntry info;
  if (path != "/" && !files_->stat(path.c_str(), info)) {
    printFormat(Kind::kError, "não encontrado: %s", cmdline::pretty(path.c_str()).c_str());
    return;
  }
  if (path == "/" || info.directory) {
    services_->filesApp->openAt(path.c_str());
    services_->apps->push(services_->filesApp);
    return;
  }
  services_->editorApp->openFile(path.c_str());
  services_->apps->push(services_->editorApp);
}

// ------------------------------------------------------------------ apps

void TerminalApp::cmdChat(int, char**, const char*) {
  services_->apps->push(services_->chatApp);
}

void TerminalApp::cmdFiles(int argc, char* argv[], const char*) {
  const PString path = resolve(argc >= 2 ? argv[1] : "");
  services_->filesApp->openAt(isDirectory(*files_, path) ? path.c_str() : cwd_.c_str());
  services_->apps->push(services_->filesApp);
}

void TerminalApp::cmdEditor(int argc, char* argv[], const char* line) {
  if (argc >= 2) {
    cmdOpen(argc, argv, line);
    return;
  }
  services_->editorApp->openStart();
  services_->apps->push(services_->editorApp);
}

void TerminalApp::cmdDiag(int argc, char* argv[], const char*) {
  HealthMonitor* health = services_->health;
  if (health == nullptr) {
    print(Kind::kError, "monitor de saúde indisponível");
    return;
  }
  if (argc >= 2 && (strcmp(argv[1], "salvar") == 0 || strcmp(argv[1], "save") == 0)) {
    PString path;
    if (!health->saveReport(path)) {
      print(Kind::kError, "MicroSD indisponível");
      return;
    }
    printFormat(Kind::kOutput, "relatório salvo em %s", path.c_str());
    return;
  }
  const PString text = health->report();
  print(Kind::kOutput, text.c_str());
}

void TerminalApp::cmdLab(int, char**, const char*) {
  if (services_->labApp != nullptr) services_->apps->push(services_->labApp);
}

void TerminalApp::cmdScripts(int, char**, const char*) {
  if (services_->scriptsApp != nullptr) services_->apps->push(services_->scriptsApp);
}

void TerminalApp::cmdRun(int argc, char* argv[], const char*) {
  // The command the user typed decides the language (run: by extension or
  // by the block's fence tag).
  bool forced = false;
  ScriptRunner::Lang lang = ScriptRunner::Lang::kPython;
  if (strcmp(argv[0], "python") == 0 || strcmp(argv[0], "py") == 0 || strcmp(argv[0], "python3") == 0) {
    forced = true;
  } else if (strcmp(argv[0], "js") == 0 || strcmp(argv[0], "node") == 0) {
    forced = true;
    lang = ScriptRunner::Lang::kJavaScript;
  }
  if (argc < 2) {
    printFormat(Kind::kError, "uso: %s <arquivo%s|n do bloco>", argv[0],
                forced ? (lang == ScriptRunner::Lang::kPython ? ".py" : ".js") : "");
    print(Kind::kMuted, "não há modo interativo: crie o script no editor ou peça à IA e rode com run");
    return;
  }
  ScriptsApp* scripts = services_->scriptsApp;
  if (scripts == nullptr) return;
  char* end = nullptr;
  strtol(argv[1], &end, 10);
  if (end != argv[1] && *end == '\0') {  // a number: code block of this session
    size_t index = 0;
    if (!blockArg(argc, argv, index)) return;
    const CodeBlock& block = blocks_[index];
    ScriptRunner::Lang blockLang;
    if (!CodeActions::runnable(block, blockLang)) {
      printFormat(Kind::kError, "o bloco %u não é Python nem JavaScript", static_cast<unsigned>(index + 1));
      return;
    }
    if (forced && blockLang != lang) {
      printFormat(Kind::kError, "o bloco %u é %s: use run %u", static_cast<unsigned>(index + 1),
                  ScriptRunner::langName(blockLang), static_cast<unsigned>(index + 1));
      return;
    }
    if (actions_.run(block, index + 1)) print(Kind::kMuted, "revise o código e escolha Executar agora");
    return;
  }
  const PString path = resolve(argv[1]);
  ScriptRunner::Lang fileLang;
  if (!ScriptRunner::langForPath(path.c_str(), fileLang)) {
    printFormat(Kind::kError, "não é um script .py ou .js: %s", cmdline::pretty(path.c_str()).c_str());
    return;
  }
  if (forced && fileLang != lang) {
    printFormat(Kind::kError, "%s é %s: use run", cmdline::pretty(path.c_str()).c_str(), ScriptRunner::langName(fileLang));
    return;
  }
  if (scripts->runFile(path.c_str())) print(Kind::kMuted, "confira as permissões e escolha Executar agora");
}

void TerminalApp::cmdSettings(int, char**, const char*) {
  services_->apps->push(services_->settingsApp);
}

void TerminalApp::cmdSystem(int, char**, const char*) {
  if (services_->systemApp != nullptr) services_->apps->push(services_->systemApp);
}

// ------------------------------------------------------------------ ia

void TerminalApp::cmdAi(int, char**, const char* line) {
  const char* question = cmdline::rest(line, 1);
  if (*question == '\0') {
    aiMode_ = true;
    print(Kind::kOk, "modo IA: o que você digitar vai para a IA.");
    print(Kind::kMuted, "'sair' volta aos comandos; comece com / para rodar um comando (ex.: /ls)");
    return;
  }
  askAi(PString(question));
}

void TerminalApp::cmdFileTask(int argc, char* argv[], const char* line) {
  if (argc < 2) {
    printFormat(Kind::kError, "uso: %s <arquivo> [nota]", argv[0]);
    return;
  }
  const char* task = kExplain;
  if (strcmp(argv[0], "fix") == 0) {
    task = kFix;
  } else if (strcmp(argv[0], "refactor") == 0) {
    task = kRefactor;
  } else if (strcmp(argv[0], "optimize") == 0) {
    task = kOptimize;
  } else if (strcmp(argv[0], "review") == 0) {
    task = kReview;
  }
  const bool rewrites = task == kFix || task == kRefactor || task == kOptimize;
  if (rewrites) {
    const char* mime = mimeForPath(argv[1]);
    if (mime != nullptr && strncmp(mime, "text/", 5) != 0) {
      print(Kind::kError, "esse pedido é para arquivos de texto ou código");
      return;
    }
  }
  const PString path = resolve(argv[1]);
  askAboutFile(path.c_str(), task, cmdline::rest(line, 2));
}

void TerminalApp::cmdLog(int argc, char* argv[], const char*) {
  if (argc < 2) {
    print(Kind::kError, "uso: log <arquivo>");
    return;
  }
  const PString path = resolve(argv[1]);
  DirEntry info;
  if (!files_->stat(path.c_str(), info) || info.directory) {
    printFormat(Kind::kError, "não encontrado: %s", cmdline::pretty(path.c_str()).c_str());
    return;
  }
  if (info.size <= 64UL * 1024UL) {
    // Small enough to go whole, as a text attachment.
    PString probe;
    files_->readText(path.c_str(), probe, 512);
    if (info.size == 0 || memchr(probe.data(), 0, probe.size()) != nullptr) {
      print(Kind::kError, "log vazio ou binário");
      return;
    }
    ChatAttachment attachment;
    attachment.path = path;
    attachment.name.assign(paths::base(path.c_str()));
    attachment.mime.assign("text/plain");
    attachment.size = info.size;
    printFormat(Kind::kMuted, "enviando %s para a IA…", attachment.name.c_str());
    askAi(PString(kLogTask), &attachment);
    return;
  }
  PString tail;
  if (!files_->readRange(path.c_str(), info.size - kLogTail, kLogTail, tail)) {
    print(Kind::kError, "não foi possível ler o log");
    return;
  }
  if (memchr(tail.data(), 0, tail.size()) != nullptr) {
    print(Kind::kError, "arquivo binário");
    return;
  }
  // Start at a line boundary.
  const size_t firstBreak = tail.find('\n');
  if (firstBreak != PString::npos && firstBreak + 1 < tail.size()) tail.erase(0, firstBreak + 1);
  PString prompt(kLogTask);
  char note[96];
  snprintf(note, sizeof(note), "\n\nÚltimos %u bytes de %s (o arquivo tem %u bytes):\n````\n",
           static_cast<unsigned>(tail.size()), paths::base(path.c_str()), static_cast<unsigned>(info.size));
  prompt += note;
  prompt += tail;
  prompt += "\n````";
  printFormat(Kind::kMuted, "enviando os últimos %u KB de %s…", static_cast<unsigned>(tail.size() / 1024),
              paths::base(path.c_str()));
  askAi(prompt);
}

void TerminalApp::cmdOrganize(int argc, char* argv[], const char*) {
  const PString target = resolve(argc >= 2 ? argv[1] : "");
  if (!files_->available() || !isDirectory(*files_, target)) {
    printFormat(Kind::kError, "pasta não encontrada: %s", cmdline::pretty(target.c_str()).c_str());
    return;
  }
  PString tree = cmdline::pretty(target.c_str());
  tree += '\n';
  size_t count = 0;
  buildTree(*files_, target.c_str(), PString(), 3, tree, count);
  PString prompt(kOrganizeTask);
  prompt += "\n\nPasta atual do terminal: ";
  prompt += cmdline::pretty(cwd_.c_str());
  prompt += "\n```\n";
  prompt += tree;
  prompt += "```";
  printFormat(Kind::kMuted, "enviando a lista de %u itens para a IA…", static_cast<unsigned>(count));
  askAi(prompt);
}

void TerminalApp::cmdNew(int, char**, const char*) {
  if (streaming_) {
    print(Kind::kError, "aguarde a resposta atual (botão de usuário cancela)");
    return;
  }
  session_.clear();
  blocks_.clear();
  print(Kind::kOk, "nova sessão de IA: o contexto anterior foi esquecido (continua salvo no Chat)");
}

void TerminalApp::cmdProvider(int argc, char* argv[], const char*) {
  AiProviderId provider = config_->prefs().provider;
  if (argc >= 2) {
    if (!AiConfig::parseProvider(argv[1], provider)) {
      print(Kind::kError, "uso: provider claude|gemini");
      return;
    }
    config_->prefs().provider = provider;
    config_->save();
  }
  printFormat(Kind::kOutput, "provedor: %s · %s", AiConfig::providerName(provider),
              AiConfig::modelLabel(config_->model(provider)));
  if (!config_->hasKey(provider)) {
    print(Kind::kError, "sem chave de API: Configurações → Inteligência artificial");
  }
}

void TerminalApp::cmdModel(int, char**, const char*) {
  const AiProviderId provider = config_->prefs().provider;
  printFormat(Kind::kOutput, "%s: %s", AiConfig::providerName(provider), config_->model(provider));
  print(Kind::kMuted, "para trocar: Configurações → Inteligência artificial");
}

// ------------------------------------------------------------------ código

void TerminalApp::cmdBlocks(int, char**, const char*) {
  if (blocks_.empty()) {
    print(Kind::kMuted, "nenhum bloco de código nesta sessão");
    return;
  }
  PString text;
  for (size_t i = 0; i < blocks_.size(); ++i) {
    const CodeBlock& block = blocks_[i];
    const PString name = codeblocks::suggestedName(block, i + 1);
    char line[96];
    snprintf(line, sizeof(line), "[%u] %s · %u linha%s%s\n", static_cast<unsigned>(i + 1), name.c_str(),
             static_cast<unsigned>(block.lines), block.lines == 1 ? "" : "s", block.closed ? "" : " · incompleto");
    text += line;
  }
  print(Kind::kBlock, text.c_str());
}

void TerminalApp::cmdView(int argc, char* argv[], const char*) {
  size_t index = 0;
  if (blockArg(argc, argv, index)) viewBlock(index);
}

void TerminalApp::cmdSave(int argc, char* argv[], const char*) {
  size_t index = 0;
  if (!blockArg(argc, argv, index)) return;
  const CodeBlock& block = blocks_[index];
  if (argc < 3) {
    actions_.save(block, index + 1, [this](const PString& path) {
      printFormat(Kind::kOk, "salvo: %s", cmdline::pretty(path.c_str()).c_str());
    });
    return;
  }
  // "save 1 nome.py" → default folder; "save 1 ~/PROJECTS/x.py" → that path.
  PString directory(codeblocks::folderFor(block.lang.c_str()));
  PString name(argv[2]);
  if (strchr(argv[2], '/') != nullptr || argv[2][0] == '~') {
    const PString full = resolve(argv[2]);
    directory = paths::parent(full.c_str());
    name.assign(paths::base(full.c_str()));
  }
  if (!paths::validName(name.c_str())) {
    print(Kind::kError, "nome inválido");
    return;
  }
  const PString path = actions_.write(block, directory.c_str(), name.c_str());
  if (!path.empty()) printFormat(Kind::kOk, "salvo: %s", cmdline::pretty(path.c_str()).c_str());
}

void TerminalApp::cmdEdit(int argc, char* argv[], const char*) {
  size_t index = 0;
  if (blockArg(argc, argv, index)) actions_.edit(blocks_[index], index + 1);
}

void TerminalApp::cmdCopy(int argc, char* argv[], const char*) {
  size_t index = 0;
  if (!blockArg(argc, argv, index)) return;
  actions_.copy(blocks_[index]);
  printFormat(Kind::kOk, "bloco %u copiado; cole no editor (menu Linha → Colar)", static_cast<unsigned>(index + 1));
}

void TerminalApp::cmdChange(int argc, char* argv[], const char* line) {
  size_t index = 0;
  if (!blockArg(argc, argv, index)) return;
  const char* request = cmdline::rest(line, 2);
  if (*request == '\0') {
    print(Kind::kError, "uso: change <n> <o que mudar>");
    return;
  }
  const CodeBlock& block = blocks_[index];
  const PString name = codeblocks::suggestedName(block, index + 1);
  PString prompt("Altere o arquivo `");
  prompt += name;
  prompt += "` abaixo assim: ";
  prompt += request;
  prompt += "\nResponda com o arquivo completo em um bloco de código com o mesmo nome e resuma as mudanças.\n";
  // Fence longer than any run of backticks inside the code.
  size_t run = 0;
  size_t longest = 0;
  for (char c : block.code) {
    run = c == '`' ? run + 1 : 0;
    if (run > longest) longest = run;
  }
  const PString fence(std::max<size_t>(3, longest + 1), '`');
  prompt += fence;
  prompt += block.lang;
  prompt += '\n';
  prompt += block.code;
  prompt += fence;
  askAi(prompt);
}

// ------------------------------------------------------------------ usb

void TerminalApp::cmdUsb(int argc, char* argv[], const char*) {
  UsbService* usb = services_->usb;
  UsbApp* app = services_->usbApp;
  if (usb == nullptr || app == nullptr) {
    print(Kind::kError, "USB indisponível neste firmware");
    return;
  }
  if (argc < 2 || strcmp(argv[1], "status") == 0) {
    const UsbService::Prefs& p = usb->prefs();
    printFormat(Kind::kOutput, "modo: %s", usb->active() ? "USB (teclado + porta de dados)" : "console (Web Flasher)");
    if (usb->active()) {
      printFormat(Kind::kOutput, "computador: %s", !usb->mounted() ? "não conectado" : (usb->suspended() ? "em repouso" : "conectado"));
      printFormat(Kind::kOutput, "receptor: %s · Caps Lock: %s", usb->receiverConnected() ? "conectado" : "não",
                  usb->capsLock() ? "ligado" : "desligado");
    }
    printFormat(Kind::kOutput, "teclado: %s · %s (%u teclas/s) · quebra de linha: %s", hid::shortName(p.layout),
                UsbService::speedLabel(p.speed), UsbService::kSpeeds[p.speed], UsbService::newlineLabel(p.newline));
    print(Kind::kMuted, "usb abrir · usb type <n> (bloco) · usb type <arquivo> · usb send <arquivo>");
    return;
  }
  if (strcmp(argv[1], "abrir") == 0 || strcmp(argv[1], "open") == 0) {
    services_->apps->push(app);
    return;
  }
  if (strcmp(argv[1], "type") == 0 || strcmp(argv[1], "digitar") == 0) {
    if (argc < 3) {
      print(Kind::kError, "uso: usb type <n do bloco> | usb type <arquivo>");
      return;
    }
    char* end = nullptr;
    strtol(argv[2], &end, 10);
    if (end != argv[2] && *end == '\0') {  // a number: code block of this session
      size_t index = 0;
      if (!blockArg(argc - 1, argv + 1, index)) return;
      const CodeBlock& block = blocks_[index];
      const PString name = codeblocks::suggestedName(block, index + 1);
      print(Kind::kMuted, "confira a prévia e escolha Digitar agora");
      app->typeText(block.code.data(), block.code.size(), block.filename.empty() ? name.c_str() : block.filename.c_str());
      return;
    }
    const PString path = resolve(argv[2]);
    if (app->typeFile(path.c_str())) print(Kind::kMuted, "confira a prévia e escolha Digitar agora");
    return;
  }
  if (strcmp(argv[1], "send") == 0 || strcmp(argv[1], "enviar") == 0) {
    if (argc < 3) {
      print(Kind::kError, "uso: usb send <arquivo>");
      return;
    }
    const PString path = resolve(argv[2]);
    DirEntry info;
    if (!files_->stat(path.c_str(), info) || info.directory) {
      printFormat(Kind::kError, "arquivo não encontrado: %s", cmdline::pretty(path.c_str()).c_str());
      return;
    }
    print(Kind::kMuted, "abra o receptor no computador: python tembed_receiver.py");
    app->sendFile(path.c_str());
    return;
  }
  printFormat(Kind::kError, "subcomando desconhecido: %s (veja help usb)", argv[1]);
}
