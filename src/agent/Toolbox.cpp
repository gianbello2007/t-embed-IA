#include "agent/Toolbox.h"

#include <time.h>

#include "agent/LedShow.h"
#include "agent/Melody.h"
#include "agent/Notebook.h"
#include "agent/ReminderBook.h"
#include "agent/Signals.h"
#include "ai/AiConfig.h"
#include "ai/AiService.h"
#include "apps/EditorApp.h"
#include "apps/FilesApp.h"
#include "apps/ScriptsApp.h"
#include "apps/SettingsApp.h"
#include "apps/TerminalApp.h"
#include "apps/UsbApp.h"
#include "core/AppManager.h"
#include "core/PowerManager.h"
#include "core/Version.h"
#include "hardware/Battery.h"
#include "hardware/Cc1101.h"
#include "hardware/Display.h"
#include "hardware/Pn532.h"
#include "hardware/Rgb.h"
#include "hardware/Storage.h"
#include "lab/RadioMath.h"
#include "script/ScriptRunner.h"
#include "script/ScriptSandbox.h"
#include "services/FileOps.h"
#include "services/ReminderService.h"
#include "services/Settings.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"
#include "usb/UsbService.h"

namespace agent {
namespace {
constexpr const char* kNotesPath = "/T-EMBED-AI/CONFIG/memoria.txt";
constexpr size_t kReadBytes = 8 * 1024;
constexpr size_t kMaxWriteBytes = 64 * 1024;
constexpr size_t kOutputBytes = 6 * 1024;
constexpr size_t kMaxListed = 100;
constexpr uint32_t kScriptMs = 5 * 60 * 1000;
constexpr uint32_t kRadioMs = 2000;
constexpr uint32_t kWifiMs = 20000;
constexpr uint32_t kSearchMs = 90000;
constexpr uint32_t kPcLinkMs = 45000;   // time to plug the cable and open the program
constexpr uint32_t kPcAcceptMs = 10000;
constexpr uint32_t kPcMs = 90000;
constexpr uint32_t kMaxImageBytes = 3500 * 1024;  // the APIs take 5 MB in base64

const char* const kWeekdays[] = {"domingo", "segunda-feira", "terça-feira", "quarta-feira",
                                 "quinta-feira", "sexta-feira", "sábado"};

void add(PString& out, const char* format, ...) __attribute__((format(printf, 2, 3)));
void add(PString& out, const char* format, ...) {
  char line[256];
  va_list args;
  va_start(args, format);
  const int length = vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  if (length > 0) out.append(line, wholeText(line, min<size_t>(length, sizeof(line) - 1)));
}

void sizeLabel(uint64_t bytes, char* out, size_t size) {
  if (bytes < 1024) {
    snprintf(out, size, "%u bytes", static_cast<unsigned>(bytes));
  } else if (bytes < 1024 * 1024) {
    snprintf(out, size, "%.1f KB", bytes / 1024.0);
  } else if (bytes < 1024ULL * 1024 * 1024) {
    snprintf(out, size, "%.1f MB", bytes / (1024.0 * 1024));
  } else {
    snprintf(out, size, "%.1f GB", bytes / (1024.0 * 1024 * 1024));
  }
}

// "quinta-feira, 31/12/2026, 14:32"
bool nowLabel(const TimeService& clock, char* out, size_t size) {
  if (!clock.valid()) return false;
  const time_t now = time(nullptr);
  struct tm local;
  localtime_r(&now, &local);
  char date[32];
  strftime(date, sizeof(date), "%d/%m/%Y, %H:%M", &local);
  snprintf(out, size, "%s, %s", kWeekdays[local.tm_wday], date);
  return true;
}
}  // namespace

// ------------------------------------------------------------------ calls

void Toolbox::finish(const char* text) { finish(PString(text)); }

void Toolbox::finish(PString&& text) {
  result_ = std::move(text);
  failed_ = false;
  state_ = State::kDone;
  work_ = Work::kNone;
}

void Toolbox::fail(const char* text) {
  finish(PString(text));
  failed_ = true;
}

PString Toolbox::describe(const PString& name, const PString& input) {
  ToolId id;
  if (!findTool(name.c_str(), id)) return name;
  JsonArgs args;
  args.parse(input.empty() ? PString("{}") : input);
  char line[96];
  describeCall(id, args, line, sizeof(line));
  return PString(line);
}

void Toolbox::start(const PString& name, const PString& input) {
  if (busy()) cancel();
  result_.clear();
  image_ = ChatAttachment();
  label_.clear();
  input_ = input.empty() ? PString("{}") : input;
  usbAsked_ = pcAnswered_ = false;
  failed_ = false;
  hint_ = "";
  work_ = Work::kNone;
  startedAt_ = millis();
  if (!findTool(name.c_str(), id_)) {
    fail("Essa função não existe neste aparelho.");
    return;
  }
  if (!args_.parse(input_)) {
    // The form the Claude documentation asks for: the text as it came.
    PString text("{\"INVALID_JSON\":\"");
    for (char c : input) {
      if (text.size() > 2000) break;
      if (c == '"' || c == '\\') text += '\\';
      if (static_cast<uint8_t>(c) >= ' ') text += c;
    }
    text += "\"}";
    fail(text.c_str());
    return;
  }
  // Required arguments, before anything happens.
  const char* required = toolSpec(id_).required;
  for (const char* at = required; at != nullptr && (at = strchr(at, '"')) != nullptr;) {
    const char* end = strchr(at + 1, '"');
    if (end == nullptr) break;
    const PString key(at + 1, static_cast<size_t>(end - at - 1));
    if (!args_.has(key.c_str()) && !(id_ == ToolId::kPcAct && args_.nested(key.c_str()))) {
      PString text("Falta o argumento ");
      text += key;
      fail(text.c_str());
      return;
    }
    at = end + 1;
  }
  state_ = State::kWorking;
  run();
}

void Toolbox::run() {
  switch (id_) {
    case ToolId::kStatus: status(); break;
    case ToolId::kLeds: leds(); break;
    case ToolId::kSound: sound(); break;
    case ToolId::kAdjust: adjust(); break;
    case ToolId::kOpenApp: openApp(); break;
    case ToolId::kAddReminder: addReminder(); break;
    case ToolId::kListReminders: listReminders(); break;
    case ToolId::kRemoveReminder: removeReminder(); break;
    case ToolId::kListFiles: listFiles(); break;
    case ToolId::kReadFile: readFile(); break;
    case ToolId::kWriteFile: writeFile(false); break;
    case ToolId::kDeleteFile: deleteFile(false); break;
    case ToolId::kRunCode: {
      if (args_.text("codigo")[0] == '\0') {
        fail("O código veio vazio.");
        break;
      }
      ask("Roda dentro do aparelho, sem internet",
          PString(args_.text("codigo")), "Ver código");
      break;
    }
    case ToolId::kReadNfc: startNfc(); break;
    case ToolId::kMeasureRadio: startRadio(); break;
    case ToolId::kScanWifi:
      scanBefore_ = services_->wifi->scanCompletedAt();
      services_->wifi->requestScan();
      work_ = Work::kWifi;
      limitMs_ = kWifiMs;
      hint_ = "Procurando redes…";
      break;
    case ToolId::kPcAct:
    case ToolId::kPcScreen:
    case ToolId::kPcLook:
    case ToolId::kPcWrite: startPc(); break;
    case ToolId::kRemember: remember(); break;
    case ToolId::kForget: forget(); break;
    case ToolId::kSearchWeb: {
      if (services_->ai->busy()) {
        fail("A IA está ocupada com outra tarefa. Tente de novo.");
        break;
      }
      if (!services_->ai->startSearch(PString(args_.text("consulta")))) {
        const PString why = services_->ai->reply().error;
        services_->ai->acknowledge();
        fail(why.empty() ? "Não foi possível pesquisar agora." : why.c_str());
        break;
      }
      work_ = Work::kSearch;
      limitMs_ = kSearchMs;
      hint_ = "Pesquisando na web…";
      break;
    }
  }
}

void Toolbox::ask(const char* detail, PString&& preview, const char* previewName, const char* title) {
  if (services_->apps->depth() >= AppManager::kMaxDepth || services_->apps->contains(&confirm_)) {
    fail("Não deu para pedir a confirmação: há telas demais abertas. Peça à pessoa para voltar ao Início.");
    return;
  }
  char what[96];
  describeCall(id_, args_, what, sizeof(what));
  confirm_.ask(title != nullptr ? title : what, detail, std::move(preview), previewName);
  state_ = State::kAsking;
  services_->apps->push(&confirm_);
}

void Toolbox::letGo() {
  switch (work_) {
    case Work::kScript:
      services_->scripts->stop();
      scriptDraining_ = true;
      break;
    case Work::kNfc: services_->nfc->stop(); break;
    case Work::kRadio: services_->cc1101->sleep(); break;
    case Work::kSearch:
      services_->ai->cancel();
      searchDraining_ = true;
      break;
    case Work::kPc: services_->usb->cancelVoice(); break;
    default: break;
  }
  work_ = Work::kNone;
}

void Toolbox::cancel() {
  if (state_ == State::kAsking) confirm_.withdraw();
  if (!busy()) return;
  letGo();
  fail("Cancelado pela pessoa.");
}

void Toolbox::tick() {
  if (scriptDraining_ && services_->scripts->state() != ScriptRunner::State::kRunning) {
    scriptDraining_ = false;
    PVector<ScriptRunner::Chunk> rest;
    services_->scripts->takeOutput(rest);
    services_->scripts->finish();
  }
  if (searchDraining_ && services_->ai->finished()) {
    searchDraining_ = false;
    services_->ai->acknowledge();
  }
  if (state_ == State::kAsking) {
    if (work_ == Work::kPc && voice::finished(services_->usb->voiceStatus().stage)) {
      confirm_.withdraw();  // the program was closed or the cable pulled
      state_ = State::kWorking;
      return;
    }
    if (confirm_.timedOut()) {
      confirm_.withdraw();
      letGo();
      fail("A pessoa não respondeu ao pedido de confirmação: nada foi feito.");
      return;
    }
    switch (confirm_.answer()) {
      case ConfirmApp::Answer::kPending: return;
      case ConfirmApp::Answer::kNo:
        letGo();
        fail("A pessoa recusou: nada foi feito.");
        return;
      case ConfirmApp::Answer::kYes: break;
    }
    state_ = State::kWorking;
    startedAt_ = millis();
    if (id_ == ToolId::kRunCode) startScript();
    if (id_ == ToolId::kWriteFile) writeFile(true);
    if (id_ == ToolId::kDeleteFile) deleteFile(true);
    if (work_ == Work::kPc) {
      pcAnswered_ = true;
      services_->usb->replyVoice(true);
    } else if (usbAsked_) {
      const char* error = nullptr;
      if (!services_->usb->activate(error)) {
        fail(error != nullptr ? error : "Não foi possível ligar o modo USB.");
        return;
      }
      work_ = Work::kPcLink;
      limitMs_ = kPcLinkMs;
    }
    return;
  }
  if (state_ != State::kWorking) return;
  switch (work_) {
    case Work::kNone: break;
    case Work::kScript: tickScript(); break;
    case Work::kNfc: tickNfc(); break;
    case Work::kRadio: tickRadio(); break;
    case Work::kWifi: tickWifi(); break;
    case Work::kSearch: tickSearch(); break;
    case Work::kPcLink: tickPcLink(); break;
    case Work::kPc: tickPc(); break;
  }
}

void Toolbox::turnEnded() {
  App* app = opening_;
  opening_ = nullptr;
  if (app == nullptr || services_->apps->contains(app)) return;
  services_->apps->push(app);
}

// ----------------------------------------------------------------- device

void Toolbox::status() {
  PString out;
  char text[64];
  if (nowLabel(*services_->clock, text, sizeof(text))) {
    add(out, "Agora: %s\n", text);
  } else {
    out += "Agora: relógio ainda sem acertar (falta Wi-Fi)\n";
  }
  const Battery::Reading& b = services_->battery->reading();
  if (b.valid) {
    add(out, "Bateria: %u%%, %s, %.2f V, %d mA, %.1f °C", b.percent,
        b.usbPower ? Battery::chargeLabel(b.charge) : "descarregando", b.millivolts / 1000.0, b.milliamps,
        static_cast<double>(b.temperatureC));
    if (!b.usbPower && b.minutesToEmpty != Battery::kNotAvailable) {
      add(out, ", autonomia de %u h %02u", b.minutesToEmpty / 60, b.minutesToEmpty % 60);
    }
    out += '\n';
  } else {
    out += "Bateria: sem leitura\n";
  }
  const WiFiService& wifi = *services_->wifi;
  if (wifi.connected()) {
    add(out, "Wi-Fi: conectado a %s, sinal %ld dBm\n", wifi.currentSsid(), static_cast<long>(wifi.rssi()));
  } else {
    add(out, "Wi-Fi: %s\n", wifi.stateLabel());
  }
  if (services_->storage->isMounted()) {
    char total[24];
    sizeLabel(services_->files->freeBytes(), text, sizeof(text));
    sizeLabel(services_->files->totalBytes(), total, sizeof(total));
    add(out, "MicroSD: %s livres de %s\n", text, total);
  } else {
    out += "MicroSD: sem cartão\n";
  }
  const SettingsData& cfg = services_->settings->data();
  add(out, "Brilho da tela: %u%%; volume: %u%%; LEDs: %u%%\n", cfg.brightness * 100 / 16,
      services_->aiConfig->prefs().volume, cfg.ledBrightness * 100 / 255);
  add(out, "Lembretes ativos: %u\n", static_cast<unsigned>(services_->reminders->all().size()));
  const UsbService& usb = *services_->usb;
  out += usb.assistantConnected() ? "Computador: ligado ao programa T-Embed PC\n"
         : usb.mounted()          ? "Computador: cabo USB ligado, sem o programa T-Embed PC\n"
                                  : "Computador: sem ligação USB\n";
  add(out, "Ligado há %lu min; firmware %s", static_cast<unsigned long>(millis() / 60000), kFirmwareVersion);
  finish(std::move(out));
}

void Toolbox::leds() {
  const char* effect = args_.text("efeito");
  if (strcmp(effect, "normal") == 0) {
    services_->signals->stopLeds();
    finish("LEDs de volta ao normal.");
    return;
  }
  LedShow show;
  if (!LedShow::parseEffect(effect, show.effect)) {
    fail("Efeito desconhecido.");
    return;
  }
  if (args_.has("cor") && args_.text("cor")[0] != '\0' && !LedShow::parseColor(args_.text("cor"), show.color)) {
    fail("Cor inválida: use #RRGGBB.");
    return;
  }
  const long seconds = constrain(args_.integer("segundos", 10), 1L, 3600L);
  if (!services_->signals->showLeds(show, static_cast<uint32_t>(seconds) * 1000)) {
    fail("Os LEDs estão em uso por um script.");
    return;
  }
  PString out;
  add(out, "LEDs acesos por %ld s.", seconds);
  if (services_->settings->data().ledBrightness == 0) out += " Atenção: o brilho dos LEDs está em 0%.";
  finish(std::move(out));
}

void Toolbox::sound() {
  PVector<Note> notes;
  PString bad;
  const char* text = args_.text("notas");
  if (text[0] == '\0') {
    text = melodyFor(args_.has("sinal") ? args_.text("sinal") : "aviso");
    if (text == nullptr) {
      fail("Sinal desconhecido.");
      return;
    }
  }
  if (!parseMelody(text, notes, bad)) {
    PString out("Nota inválida: ");
    out += bad;
    fail(out.c_str());
    return;
  }
  const uint32_t length = melodyMs(notes);
  if (length > kMaxMelodyMs) {
    fail("A melodia passa de 20 segundos.");
    return;
  }
  const uint8_t volume = services_->aiConfig->prefs().volume;
  const char* why = "";
  if (!services_->signals->play(notes, volume, why)) {
    PString out("Não deu para tocar: ");
    out += why;
    fail(out.c_str());
    return;
  }
  PString out;
  add(out, "Tocando (%.1f s).", length / 1000.0);
  if (volume == 0) out += " Atenção: o volume está em 0%.";
  finish(std::move(out));
}

void Toolbox::adjust() {
  PString out;
  SettingsData& cfg = services_->settings->data();
  if (args_.has("brilho")) {
    const long percent = constrain(args_.integer("brilho", 100), 5L, 100L);
    cfg.brightness = static_cast<uint8_t>(constrain((percent * 16 + 50) / 100, 1L, 16L));
    services_->power->wake();
    services_->display->setBacklight(cfg.brightness);
    add(out, "Brilho da tela em %u%%. ", cfg.brightness * 100 / 16);
  }
  if (args_.has("brilho_leds")) {
    const long percent = constrain(args_.integer("brilho_leds", 8), 0L, 100L);
    cfg.ledBrightness = static_cast<uint8_t>(percent * 255 / 100);
    services_->rgb->setBrightness(cfg.ledBrightness);
    add(out, "LEDs em %ld%%. ", percent);
  }
  bool saved = out.empty() || services_->settings->save();
  if (args_.has("volume")) {
    const long percent = constrain(args_.integer("volume", 60), 0L, 100L);
    services_->aiConfig->prefs().volume = static_cast<uint8_t>(percent);
    saved = services_->aiConfig->save() && saved;
    add(out, "Volume em %ld%%. ", percent);
  }
  if (out.empty()) {
    fail("Diga o que mudar: brilho, volume ou brilho_leds.");
    return;
  }
  if (!saved) out += "Mas não foi possível gravar: volta ao anterior quando desligar.";
  finish(std::move(out));
}

void Toolbox::openApp() {
  const char* name = args_.text("app");
  App* app = nullptr;
  if (strcmp(name, "bate-papo") == 0) app = services_->talkApp;
  if (strcmp(name, "voz-no-pc") == 0) app = services_->pcVoiceApp;
  if (strcmp(name, "celular") == 0) app = services_->phoneApp;
  if (strcmp(name, "terminal") == 0) app = services_->terminalApp;
  if (strcmp(name, "arquivos") == 0) app = services_->filesApp;
  if (strcmp(name, "editor") == 0) app = services_->editorApp;
  if (strcmp(name, "scripts") == 0) app = services_->scriptsApp;
  if (strcmp(name, "usb") == 0) app = services_->usbApp;
  if (strcmp(name, "laboratorio") == 0) app = services_->labApp;
  if (strcmp(name, "sistema") == 0) app = services_->systemApp;
  if (strcmp(name, "lembretes") == 0) app = services_->remindersApp;
  if (strcmp(name, "configuracoes") == 0) app = services_->settingsApp;
  if (app == nullptr) {
    fail("App desconhecido.");
    return;
  }
  if (services_->apps->contains(app)) {
    fail("Esse app já está aberto, atrás do Chat: a pessoa chega nele com o botão de voltar.");
    return;
  }
  opening_ = app;
  finish("O app abre assim que você terminar a resposta.");
}

// -------------------------------------------------------------- reminders

void Toolbox::addReminder() {
  ReminderService& reminders = *services_->reminders;
  const char* text = args_.text("texto");
  uint16_t id = 0;
  double minutes = 0;
  if (args_.has("daqui_a_minutos")) {
    if (!args_.number("daqui_a_minutos", minutes) || minutes <= 0 || minutes > 366.0 * 24 * 60) {
      fail("daqui_a_minutos precisa ser um número maior que zero (até um ano).");
      return;
    }
    id = reminders.addIn(max<uint32_t>(1, static_cast<uint32_t>(minutes * 60 + 0.5)), text);
  } else if (args_.has("quando")) {
    const uint32_t now = reminders.now();
    if (now == 0) {
      fail("O aparelho ainda não sabe a hora (falta Wi-Fi): só dá para usar daqui_a_minutos.");
      return;
    }
    const uint32_t due = ReminderBook::parseWhen(args_.text("quando"), now);
    if (due == 0) {
      fail("Horário inválido ou já passado: use HH:MM ou AAAA-MM-DD HH:MM.");
      return;
    }
    Repeat repeat = Repeat::kNone;
    if (args_.has("repetir") && !ReminderBook::parseRepeat(args_.text("repetir"), repeat)) {
      fail("Valor inválido em repetir.");
      return;
    }
    id = reminders.addAt(due, repeat, text);
  } else {
    fail("Diga daqui_a_minutos ou quando.");
    return;
  }
  const Reminder* made = reminders.find(id);
  if (made == nullptr) {
    fail("Já há 20 lembretes, o máximo. Apague algum antes.");
    return;
  }
  char when[40];
  reminders.whenLabel(*made, when, sizeof(when));
  PString out;
  add(out, "Lembrete %u criado: toca %s", id, when);
  if (made->repeat != Repeat::kNone) add(out, ", %s", ReminderBook::repeatLabel(made->repeat));
  out += '.';
  if (made->uptime) out += " O relógio ainda não foi acertado: se o aparelho desligar antes, ele se perde.";
  finish(std::move(out));
}

void Toolbox::listReminders() {
  const ReminderService& reminders = *services_->reminders;
  if (reminders.all().empty()) {
    finish("Nenhum lembrete ativo.");
    return;
  }
  PString out;
  for (const Reminder& r : reminders.all()) {
    char when[40];
    reminders.whenLabel(r, when, sizeof(when));
    add(out, "%u: %s, %s", r.id, r.text.empty() ? "timer" : r.text.c_str(), when);
    if (r.repeat != Repeat::kNone) add(out, ", %s", ReminderBook::repeatLabel(r.repeat));
    out += '\n';
  }
  finish(std::move(out));
}

void Toolbox::removeReminder() {
  const long id = args_.integer("numero", 0);
  if (id <= 0 || id > 999 || !services_->reminders->remove(static_cast<uint16_t>(id))) {
    fail("Não há lembrete com esse número.");
    return;
  }
  finish("Lembrete cancelado.");
}

// ------------------------------------------------------------------ files

bool Toolbox::cardPath(const char* key, bool write, PString& out) {
  if (!services_->storage->isMounted()) {
    fail("O aparelho está sem MicroSD.");
    return false;
  }
  const char* path = args_.text(key);
  if (!ScriptSandbox::normalize("/", path[0] != '\0' ? path : "/", out)) {
    fail("Caminho inválido.");
    return false;
  }
  const PathAccess access = pathAccess(out.c_str());
  if (access == PathAccess::kDenied || (write && access == PathAccess::kReadOnly)) {
    fail("Essa pasta é reservada ao aparelho: você não tem acesso a ela.");
    return false;
  }
  return true;
}

void Toolbox::listFiles() {
  PString folder;
  if (!cardPath("pasta", false, folder)) return;
  PVector<DirEntry> entries;
  if (!services_->files->list(folder.c_str(), entries, SortMode::kName, kMaxListed + 1)) {
    fail("A pasta não existe.");
    return;
  }
  PString out(folder);
  out += entries.empty() ? " está vazia." : ":\n";
  size_t listed = 0;
  for (const DirEntry& entry : entries) {
    if (pathAccess(paths::join(folder.c_str(), entry.name.c_str()).c_str()) == PathAccess::kDenied) continue;
    if (++listed > kMaxListed) {
      add(out, "… e mais (só os %u primeiros aparecem)\n", static_cast<unsigned>(kMaxListed));
      break;
    }
    char size[24];
    sizeLabel(entry.size, size, sizeof(size));
    out += entry.name;
    out += entry.directory ? "/" : " (";
    if (!entry.directory) {
      out += size;
      out += ')';
    }
    out += '\n';
  }
  finish(std::move(out));
}

void Toolbox::readFile() {
  PString path;
  if (!cardPath("caminho", false, path)) return;
  DirEntry entry;
  if (!services_->files->stat(path.c_str(), entry)) {
    fail("O arquivo não existe.");
    return;
  }
  if (entry.directory) {
    fail("É uma pasta: use listar_arquivos.");
    return;
  }
  const char* mime = mimeForPath(path.c_str());
  if (mime != nullptr && strncmp(mime, "image/", 6) == 0) {
    readImage(path, entry.size, mime);
    return;
  }
  const long from = args_.integer("inicio", 0);
  if (from < 0 || (from > 0 && static_cast<uint32_t>(from) >= entry.size)) {
    fail("inicio passa do fim do arquivo.");
    return;
  }
  PString text;
  if (!services_->files->readRange(path.c_str(), static_cast<uint32_t>(from), kReadBytes, text)) {
    fail("Falha ao ler o MicroSD.");
    return;
  }
  if (!looksLikeText(text.data(), text.size())) {
    fail("Não é um arquivo de texto.");
    return;
  }
  const uint32_t read = static_cast<uint32_t>(from) + text.size();
  if (read < entry.size) {
    const size_t whole = wholeText(text.data(), text.size());
    if (whole > 0) text.resize(whole);
    const uint32_t next = static_cast<uint32_t>(from) + text.size();
    add(text, "\n[continua: o arquivo tem %lu bytes; leia de novo com inicio %lu]",
        static_cast<unsigned long>(entry.size), static_cast<unsigned long>(next));
  }
  if (text.empty()) text = "[arquivo vazio]";
  finish(std::move(text));
}

void Toolbox::readImage(const PString& path, uint32_t size, const char* mime) {
  if (size == 0 || size > kMaxImageBytes) {
    fail("A imagem é grande demais para enviar: o limite é 3,5 MB.");
    return;
  }
  image_.path = path;
  image_.name.assign(paths::base(path.c_str()));
  image_.mime.assign(mime);
  image_.size = size;
  finish("A imagem está junto deste resultado.");
}

void Toolbox::writeFile(bool allowed) {
  PString path;
  if (!cardPath("caminho", true, path)) return;
  const char* content = args_.text("conteudo");
  const size_t length = strlen(content);
  if (length > kMaxWriteBytes) {
    fail("O conteúdo passa de 64 KB.");
    return;
  }
  if (!paths::validName(paths::base(path.c_str()))) {
    fail("Nome de arquivo inválido.");
    return;
  }
  FileOps& files = *services_->files;
  const PString folder = paths::parent(path.c_str());
  DirEntry entry;
  const bool exists = files.stat(path.c_str(), entry);
  if (exists && entry.directory) {
    fail("Já existe uma pasta com esse nome.");
    return;
  }
  const char* mode = args_.text("modo");
  const bool append = strcmp(mode, "acrescentar") == 0;
  const bool replace = strcmp(mode, "substituir") == 0;
  if (exists && !append && !replace) {
    fail("O arquivo já existe. Use outro nome, ou o modo substituir ou acrescentar.");
    return;
  }
  if (exists && !allowed) {
    ask(append ? "Acrescentar ao fim de um arquivo que já existe" : "Trocar o conteúdo de um arquivo que já existe",
        PString(content), "Ver texto");
    return;
  }
  if (!files.exists(folder.c_str()) && !files.makeDirectory(folder.c_str())) {
    fail("A pasta não existe e não foi possível criar.");
    return;
  }
  const bool ok = append && exists ? files.appendText(path.c_str(), content, length)
                                   : files.writeText(path.c_str(), content, length);
  if (!ok) {
    fail("Falha ao gravar no MicroSD.");
    return;
  }
  PString out(exists ? (append ? "Texto acrescentado a " : "Arquivo substituído: ") : "Arquivo criado: ");
  out += path;
  add(out, " (%u bytes gravados)", static_cast<unsigned>(length));
  finish(std::move(out));
}

void Toolbox::deleteFile(bool allowed) {
  PString path;
  if (!cardPath("caminho", true, path)) return;
  DirEntry entry;
  if (!services_->files->stat(path.c_str(), entry)) {
    fail("O arquivo não existe.");
    return;
  }
  if (entry.directory) {
    fail("Pastas não podem ser apagadas por aqui: a pessoa faz isso no app Arquivos.");
    return;
  }
  if (!allowed) {
    ask(path.c_str(), PString(), "");
    return;
  }
  if (!services_->files->removeFile(path.c_str())) {
    fail("Não foi possível apagar.");
    return;
  }
  finish("Arquivo apagado.");
}

// ---------------------------------------------------------------- scripts

void Toolbox::startScript() {
  ScriptRunner& runner = *services_->scripts;
  if (scriptDraining_ || runner.state() != ScriptRunner::State::kIdle) {
    fail("Já há um script rodando.");
    return;
  }
  ScriptRunner::Job job;
  job.lang = strcmp(args_.text("linguagem"), "javascript") == 0 ? ScriptRunner::Lang::kJavaScript
                                                                : ScriptRunner::Lang::kPython;
  job.source.assign(args_.text("codigo"));
  job.name = job.lang == ScriptRunner::Lang::kJavaScript ? "main.js" : "main.py";
  job.fromAi = true;
  char why[96] = "";
  output_.clear();
  outputCut_ = scriptTimedOut_ = false;
  if (!runner.start(std::move(job), why, sizeof(why))) {
    fail(why[0] != '\0' ? why : "Não foi possível iniciar o script.");
    return;
  }
  work_ = Work::kScript;
  limitMs_ = kScriptMs;
  hint_ = "Rodando o programa…";
}

void Toolbox::tickScript() {
  ScriptRunner& runner = *services_->scripts;
  const bool ended = runner.state() == ScriptRunner::State::kFinished;
  PVector<ScriptRunner::Chunk> chunks;
  runner.takeOutput(chunks);
  for (const ScriptRunner::Chunk& chunk : chunks) output_ += chunk.text;
  if (output_.size() > kOutputBytes * 2) {
    output_.erase(0, output_.size() - kOutputBytes);
    outputCut_ = true;
  }
  PString prompt;
  if (runner.takeInputRequest(prompt)) runner.answer(false, "");
  if (!ended) {
    if (millis() - startedAt_ > limitMs_ && !scriptTimedOut_) {
      scriptTimedOut_ = true;
      runner.stop();
    }
    return;
  }
  const script_result_t result = runner.result();
  const uint32_t elapsed = runner.elapsedMs();
  runner.finish();

  if (output_.size() > kOutputBytes) {
    size_t cut = output_.size() - kOutputBytes;
    while (cut < output_.size() && (static_cast<uint8_t>(output_[cut]) & 0xC0) == 0x80) ++cut;
    output_.erase(0, cut);
    outputCut_ = true;
  }
  PString out;
  const bool good = result.status == SCRIPT_OK;
  if (good) {
    add(out, "Terminou em %.1f s.", elapsed / 1000.0);
  } else if (scriptTimedOut_ || result.status == SCRIPT_TIMEOUT) {
    out = "Parado: passou do tempo permitido.";
  } else if (result.status == SCRIPT_STOPPED) {
    out = "Parado antes do fim.";
  } else {
    out = "Erro";
    if (result.error_line > 0) add(out, " na linha %d", result.error_line);
    out += ": ";
    out += result.error;
  }
  if (output_.empty()) {
    out += "\nO programa não escreveu nada.";
  } else {
    out += outputCut_ ? "\nSaída (só o final):\n" : "\nSaída:\n";
    out += output_;
  }
  output_.clear();
  finish(std::move(out));
  failed_ = !good;
}

// ---------------------------------------------------------------- sensors

void Toolbox::startNfc() {
  Pn532& nfc = *services_->nfc;
  if (nfc.state() != Pn532::State::kOff) {
    fail("O leitor NFC está em uso no Laboratório.");
    return;
  }
  nfc.start();
  work_ = Work::kNfc;
  limitMs_ = static_cast<uint32_t>(constrain(args_.integer("segundos", 15), 5L, 30L)) * 1000;
  hint_ = "Aproxime o cartão da placa";
  services_->power->wake();
}

void Toolbox::tickNfc() {
  Pn532& nfc = *services_->nfc;
  nfc.poll();
  pn532::TypeACard card;
  if (nfc.takeCard(card)) {
    char uid[40];
    pn532::formatUid(card, uid, sizeof(uid));
    PString out;
    add(out, "Cartão lido. Identificador: %s. Tipo provável: %s. ATQA %04X, SAK %02X.", uid, pn532::cardType(card),
        card.atqa, card.sak);
    nfc.stop();
    finish(std::move(out));
    return;
  }
  if (nfc.state() == Pn532::State::kError) {
    PString out("O leitor NFC falhou: ");
    out += nfc.error();
    nfc.stop();
    fail(out.c_str());
    return;
  }
  if (millis() - startedAt_ > limitMs_) {
    nfc.stop();
    fail("Nenhum cartão apareceu no tempo dado.");
  }
}

void Toolbox::startRadio() {
  const char* const kNames[] = {"315", "433", "868", "915"};
  size_t band = 0;
  while (band < radio::kBandCount && strcmp(kNames[band], args_.text("faixa")) != 0) ++band;
  if (band == radio::kBandCount) {
    fail("Faixa desconhecida: 315, 433, 868 ou 915.");
    return;
  }
  Cc1101& radio = *services_->cc1101;
  if (radio.receiving()) {
    fail("O rádio está em uso no Laboratório.");
    return;
  }
  if (!radio.startReceiving(band)) {
    PString out("O rádio não respondeu: ");
    out += radio.error();
    radio.sleep();
    fail(out.c_str());
    return;
  }
  samples_ = 0;
  sum_ = 0;
  highest_ = -200;
  lowest_ = 50;
  lastSample_ = millis();
  work_ = Work::kRadio;
  limitMs_ = kRadioMs;
  hint_ = "Medindo o rádio…";
}

void Toolbox::tickRadio() {
  Cc1101& radio = *services_->cc1101;
  if (millis() - lastSample_ >= 5) {
    lastSample_ = millis();
    float dbm = 0;
    uint8_t state = 0;
    // The first readings come before the receiver settles.
    if (radio.readRssi(dbm, state) && millis() - startedAt_ > 50) {
      ++samples_;
      sum_ += dbm;
      highest_ = max(highest_, dbm);
      lowest_ = min(lowest_, dbm);
    }
  }
  if (millis() - startedAt_ < limitMs_) return;
  radio.sleep();
  if (samples_ == 0) {
    fail("O rádio não devolveu leituras.");
    return;
  }
  PString out;
  add(out, "Sinal em %s MHz por 2 s (%lu leituras): média %.0f dBm, pico %.0f dBm, mínimo %.0f dBm. Sem "
      "transmissão por perto, o normal é algo entre -110 e -90 dBm.",
      args_.text("faixa"), static_cast<unsigned long>(samples_), static_cast<double>(sum_ / samples_),
      static_cast<double>(highest_), static_cast<double>(lowest_));
  finish(std::move(out));
}

void Toolbox::tickWifi() {
  const WiFiService& wifi = *services_->wifi;
  if (wifi.scanCompletedAt() == scanBefore_) {
    if (millis() - startedAt_ > limitMs_) fail("A busca por redes não terminou a tempo.");
    return;
  }
  PString out;
  add(out, "%u redes:\n", wifi.scanCount());
  for (uint8_t i = 0; i < wifi.scanCount(); ++i) {
    const WiFiService::ScanResult& network = wifi.scanResult(i);
    add(out, "%s: %ld dBm, canal %ld, %s%s\n", network.ssid[0] != '\0' ? network.ssid : "(oculta)",
        static_cast<long>(network.rssi), static_cast<long>(network.channel), network.secure ? "com senha" : "aberta",
        network.known ? ", salva no aparelho" : "");
  }
  finish(std::move(out));
}

// ---------------------------------------------------------------- computer

void Toolbox::startPc() {
  UsbService& usb = *services_->usb;
  if (usb.assistantConnected()) {
    sendPc();
    return;
  }
  if (!usb.active()) {
    usbAsked_ = true;
    ask("O Web Flasher só volta depois de reiniciar a placa", PString(), "", "Ligar a placa ao computador pelo cabo USB");
    return;
  }
  work_ = Work::kPcLink;
  limitMs_ = kPcLinkMs;
}

void Toolbox::tickPcLink() {
  const UsbService& usb = *services_->usb;
  if (usb.assistantConnected()) {
    sendPc();
    return;
  }
  hint_ = usb.mounted() ? "Abra o programa T-Embed PC" : "Conecte o cabo USB ao computador";
  if (millis() - startedAt_ <= limitMs_) return;
  fail(usb.mounted() ? "O programa T-Embed PC não está aberto no computador. A pessoa o baixa na página do Web Flasher "
                       "e deixa aberto."
                     : "O computador não está ligado: falta o cabo USB de dados.");
}

void Toolbox::sendPc() {
  UsbService& usb = *services_->usb;
  if (usb.commandActive()) {
    fail("O computador ainda está atendendo outro pedido. Tente de novo em instantes.");
    return;
  }
  PString request("{\"tool\":\"");
  request += toolSpec(id_).name;
  request += "\",\"input\":";
  request += input_;
  request += '}';
  const char* error = nullptr;
  if (!usb.startTask(request, error)) {
    PString why("Não deu para falar com o computador: ");
    why += error != nullptr ? error : "erro no USB";
    fail(why.c_str());
    return;
  }
  work_ = Work::kPc;
  startedAt_ = millis();
  limitMs_ = kPcMs;
  hint_ = "Falando com o computador…";
}

void Toolbox::tickPc() {
  UsbService& usb = *services_->usb;
  const UsbService::SendStatus sent = usb.sendStatus();
  const voice::Status now = usb.voiceStatus();
  if (sent.state == xfer::Sender::State::kFailed || sent.state == xfer::Sender::State::kCancelled) {
    PString why("O computador não recebeu o pedido: ");
    why += sent.error;
    fail(why.c_str());
    return;
  }
  const uint32_t waited = millis() - startedAt_;
  if (waited > (usb.sending() ? kPcAcceptMs : limitMs_)) {
    letGo();
    fail("O computador demorou demais para responder. O pedido pode ter sido feito só em parte.");
    return;
  }
  switch (now.stage) {
    case voice::Stage::kConfirm: {
      if (pcAnswered_) return;
      voice::DataKind kind;
      PString question;
      if (!usb.takeData(kind, question) || kind != voice::DataKind::kText) question.clear();
      const bool reads = id_ == ToolId::kPcScreen || id_ == ToolId::kPcLook;
      ask(reads ? "O que estiver lá vai para a IA" : "No computador", std::move(question), "Ver tudo", now.detail);
      if (state_ == State::kDone) usb.cancelVoice();  // no room for the question
      return;
    }
    case voice::Stage::kRunning:
      snprintf(hintText_, sizeof(hintText_), "%.90s", now.detail);
      hint_ = hintText_;
      return;
    case voice::Stage::kDone:
      label_.assign(now.heard);
      finishPc(now.detail);
      return;
    case voice::Stage::kFailed: fail(now.detail); return;
    case voice::Stage::kCancelled: fail("O pedido foi cancelado: nada mais foi feito no computador."); return;
    default: return;
  }
}

void Toolbox::finishPc(const char* detail) {
  voice::DataKind kind;
  PString data;
  if (!services_->usb->takeData(kind, data)) {
    finish(detail);
    return;
  }
  if (kind == voice::DataKind::kText) {
    finish(std::move(data));
    return;
  }
  char id[32];
  ConversationStore::newId(id, sizeof(id));
  PString path(ConversationStore::kImages);
  if (!services_->storage->isMounted() ||
      (!services_->files->exists(path.c_str()) && !services_->files->makeDirectory(path.c_str()))) {
    fail("Sem MicroSD não há onde guardar a imagem da tela.");
    return;
  }
  path += '/';
  path += id;
  path += ".jpg";
  if (!services_->files->writeText(path.c_str(), data.data(), data.size())) {
    fail("Falha ao gravar a imagem da tela no MicroSD.");
    return;
  }
  image_.path = path;
  image_.name.assign("tela.jpg");
  image_.mime.assign("image/jpeg");
  image_.size = data.size();
  finish(detail);
}

// ----------------------------------------------------------- memory and web

bool Toolbox::loadNotes(PString& out) {
  out.clear();
  if (!services_->storage->isMounted()) return false;
  if (services_->files->exists(kNotesPath)) services_->files->readText(kNotesPath, out, kMaxNotesBytes);
  return true;
}

void Toolbox::remember() {
  PString notes;
  if (!loadNotes(notes)) {
    fail("Sem MicroSD não há onde guardar a memória.");
    return;
  }
  switch (addNote(notes, args_.text("fato"))) {
    case NoteResult::kKnown: finish("Isso já estava na memória."); return;
    case NoteResult::kEmpty: fail("O fato veio vazio."); return;
    case NoteResult::kFull: fail("A memória está cheia: apague algo com esquecer."); return;
    case NoteResult::kAdded: break;
  }
  if (!services_->files->writeText(kNotesPath, notes.data(), notes.size())) {
    fail("Falha ao gravar no MicroSD.");
    return;
  }
  finish("Guardado na memória.");
}

void Toolbox::forget() {
  PString notes;
  if (!loadNotes(notes)) {
    fail("Sem MicroSD não há memória para apagar.");
    return;
  }
  const size_t gone = forgetNotes(notes, args_.text("trecho"));
  if (gone == 0) {
    fail("Nada na memória tem esse trecho.");
    return;
  }
  if (!services_->files->writeText(kNotesPath, notes.data(), notes.size())) {
    fail("Falha ao gravar no MicroSD.");
    return;
  }
  PString out;
  add(out, "%u apagado(s) da memória.", static_cast<unsigned>(gone));
  finish(std::move(out));
}

void Toolbox::tickSearch() {
  AiService& ai = *services_->ai;
  if (!ai.finished()) {
    if (millis() - startedAt_ > limitMs_) {
      letGo();
      fail("A pesquisa demorou demais.");
    }
    return;
  }
  const PString text = ai.reply().text;
  const PString error = ai.reply().error;
  ai.acknowledge();
  if (!error.empty()) {
    PString out("A pesquisa falhou: ");
    out += error;
    if (error.find("Cota") != PString::npos || error.find("permiss") != PString::npos) {
      out += " A pesquisa do Google pela API do Gemini não faz parte do plano gratuito.";
    }
    fail(out.c_str());
    return;
  }
  if (text.empty()) {
    fail("A pesquisa não trouxe resposta.");
    return;
  }
  finish(PString(text));
}

PString Toolbox::context(bool first) {
  PString out("<contexto>");
  char text[64];
  if (nowLabel(*services_->clock, text, sizeof(text))) {
    out += "\nAgora: ";
    out += text;
  }
  if (first) {
    const Battery::Reading& battery = services_->battery->reading();
    if (battery.valid) add(out, "\nBateria: %u%%%s", battery.percent, battery.usbPower ? ", no carregador" : "");
    const char* name = services_->settings->data().userName;
    if (name[0] != '\0') add(out, "\nNome da pessoa: %s", name);
    PString notes;
    if (loadNotes(notes) && !notes.empty()) {
      out += "\nMemória:\n";
      out += notes;
    }
  }
  if (out.back() != '\n') out += '\n';
  out += "</contexto>";
  return out;
}

}  // namespace agent
