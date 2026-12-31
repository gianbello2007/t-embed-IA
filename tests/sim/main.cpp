// Walks through the interface as a user would, checks every frame and saves
// pictures of the panel (PPM).  Usage: sim <output folder> <card folder>
#include <SD.h>
#include <lwip/sockets.h>
#include <signal.h>
#include <sys/stat.h>

#include "agent/Signals.h"
#include "agent/Toolbox.h"
#include "apps/AiSettingsApp.h"
#include "apps/AlertApp.h"
#include "apps/ChatApp.h"
#include "apps/EditorApp.h"
#include "apps/FilesApp.h"
#include "apps/HardwareLabApp.h"
#include "apps/PcVoiceApp.h"
#include "apps/PhoneApp.h"
#include "apps/HomeApp.h"
#include "apps/RemindersApp.h"
#include "apps/ScriptsApp.h"
#include "apps/SettingsApp.h"
#include "apps/SystemApp.h"
#include "apps/TalkApp.h"
#include "apps/TerminalApp.h"
#include "apps/UsbApp.h"
#include "core/AppManager.h"
#include "core/Clipboard.h"
#include "core/Services.h"
#include "services/FileOps.h"
#include "services/ReminderService.h"
#include "services/Settings.h"
#include "services/TimeService.h"
#include "sim.h"
#include "ui/Keyboard.h"
#include "ui/Gfx.h"

namespace {
struct Device {
  Display display;
  Gfx gfx;
  AppManager apps;
  Rgb rgb;
  SpiBus spi;
  Storage storage;
  Diagnostics diagnostics;
  Battery battery;
  WiFiService wifi;
  Settings settings;
  TimeService clock;
  AiConfig aiConfig;
  AiService ai;
  ConversationStore chats;
  Microphone mic;
  FileOps files;
  Clipboard clipboard;
  UsbService usb;
  ScriptRunner scripts;
  HealthMonitor health;
  PowerManager power;
  Speaker speaker;
  IrTransceiver ir;
  Pn532 nfc;
  Cc1101 cc1101;
  Nrf24 nrf24;
  SdBench sdBench;
  Input input;
  HomeApp home;
  ChatApp chat;
  FilesApp filesApp;
  EditorApp editor;
  TerminalApp terminal;
  UsbApp usbApp;
  ScriptsApp scriptsApp;
  SettingsApp settingsApp;
  AiSettingsApp aiSettings;
  SystemApp system;
  HardwareLabApp lab;
  PcVoiceApp pcVoice;
  PhoneApp phoneApp;
  phone::PhoneService phone;
  TalkApp talk;
  RemindersApp reminders;
  AlertApp alert;
  ReminderService agenda;
  agent::Signals signals;
  agent::Toolbox toolbox;
  Services services;
};

Device* d;
std::string outDir;
int failures = 0;
int film = -1;  // next frame number while recording
std::string filmName;

void save(const std::string& name) {
  const std::string path = outDir + "/" + name + ".ppm";
  FILE* file = fopen(path.c_str(), "wb");
  if (file == nullptr) abort();
  fprintf(file, "P6\n320 170\n255\n");
  for (auto& row : d->display.tft_.panel) {
    for (uint16_t p : row) {
      const int r = p >> 11, g = p >> 5 & 63, b = p & 31;
      const uint8_t rgb[3] = {static_cast<uint8_t>(r << 3 | r >> 2), static_cast<uint8_t>(g << 2 | g >> 4),
                              static_cast<uint8_t>(b << 3 | b >> 2)};
      fwrite(rgb, 1, 3, file);
    }
  }
  fclose(file);
}

// The panel must show exactly the last frame: present() sends differences.
void checkPanel(const char* where) {
  if (d->apps.transitioning_) return;
  const Canvas& frame = d->gfx.frame_;
  for (int16_t y = 0; y < 170; ++y) {
    const uint8_t* row = reinterpret_cast<const uint8_t*>(const_cast<Canvas&>(frame).row(y));
    for (int16_t x = 0; x < 320; ++x) {
      const uint16_t expected = static_cast<uint16_t>(row[x * 2] << 8 | row[x * 2 + 1]);
      if (d->display.tft_.panel[y][x] != expected) {
        printf("FALHA: painel diferente do quadro em %s (%d,%d)\n", where, x, y);
        ++failures;
        return;
      }
    }
  }
}

void run(uint32_t ms) {
  const uint32_t end = sim::now + ms;
  while (sim::now < end) {
    sim::now += 16;
    d->agenda.tick();
    d->signals.tick();
    d->toolbox.tick();
    d->alert.service();
    d->chat.service();
    d->terminal.service();
    d->talk.service();
    d->apps.tick();
    d->phone.tick();
    checkPanel("run");
    if (film >= 0) {
      char number[8];
      snprintf(number, sizeof(number), "%04d", film++);
      save(filmName + "-" + number);
    }
  }
}

void send(InputEventType type, uint32_t settle = 500) {
  InputEvent event{type, sim::now};
  d->apps.handle(event);
  run(settle);
}
void click(uint32_t settle = 500) { send(InputEventType::kPrimaryClick, settle); }
void hold() { send(InputEventType::kPrimaryLongPress); }
void back(uint32_t settle = 500) { send(InputEventType::kBackClick, settle); }
void home() { send(InputEventType::kBackLongPress); }
void turn(int steps, uint32_t settle = 500) {
  for (int i = 0; i < abs(steps); ++i) {
    send(steps > 0 ? InputEventType::kRotateClockwise : InputEventType::kRotateCounterClockwise, 48);
  }
  run(settle);
}
void shot(const char* name) {
  run(32);
  save(name);
  printf("  %s\n", name);
}
void startFilm(const char* name) {
  filmName = name;
  film = 0;
}
void stopFilm() { film = -1; }

ChatMessage message(ChatRole role, const char* text) {
  ChatMessage m;
  m.role = role;
  m.text = text;
  if (role == ChatRole::kAssistant) {
    m.provider = "claude";
    m.model = d->aiConfig.model(AiProviderId::kClaude);
    m.inputTokens = 1240;
    m.outputTokens = 312;
  }
  return m;
}

void setUp(const char* card) {
  d = new Device();
  SD.root = card;
  for (const char* folder : {"/T-EMBED-AI/CONFIG", "/T-EMBED-AI/CHATS", "/T-EMBED-AI/TEMP"}) SD.mkdir(folder);
  d->files.begin(d->storage, d->spi);
  Services& s = d->services;
  s.health = &d->health;
  s.power = &d->power;
  s.apps = &d->apps;
  s.gfx = &d->gfx;
  s.display = &d->display;
  s.input = &d->input;
  s.rgb = &d->rgb;
  s.spi = &d->spi;
  s.storage = &d->storage;
  s.diagnostics = &d->diagnostics;
  s.battery = &d->battery;
  s.wifi = &d->wifi;
  s.settings = &d->settings;
  s.clock = &d->clock;
  s.aiConfig = &d->aiConfig;
  s.ai = &d->ai;
  s.chats = &d->chats;
  s.mic = &d->mic;
  s.files = &d->files;
  s.clipboard = &d->clipboard;
  s.usb = &d->usb;
  s.scripts = &d->scripts;
  s.speaker = &d->speaker;
  s.ir = &d->ir;
  s.nfc = &d->nfc;
  s.cc1101 = &d->cc1101;
  s.nrf24 = &d->nrf24;
  s.sdBench = &d->sdBench;
  s.chatApp = &d->chat;
  s.filesApp = &d->filesApp;
  s.editorApp = &d->editor;
  s.terminalApp = &d->terminal;
  s.settingsApp = &d->settingsApp;
  s.usbApp = &d->usbApp;
  s.scriptsApp = &d->scriptsApp;
  s.systemApp = &d->system;
  s.labApp = &d->lab;
  s.talkApp = &d->talk;
  s.pcVoiceApp = &d->pcVoice;
  s.remindersApp = &d->reminders;
  s.phone = &d->phone;
  s.phoneApp = &d->phoneApp;
  s.reminders = &d->agenda;
  s.signals = &d->signals;
  s.toolbox = &d->toolbox;

  setenv("TZ", "BRT3", 1);
  tzset();
  d->settings.begin();
  d->clock.begin(d->settings.timezonePosix());
  d->aiConfig.begin();
  d->aiConfig.setKey(AiProviderId::kClaude, "sk-" "ant-" "simulador-000000000000000000000000000000000000000");
  d->ai.config_ = &d->aiConfig;

  Battery::Reading& b = d->battery.reading_;
  b.valid = b.gaugePresent = b.chargerPresent = true;
  b.percent = 76;
  b.millivolts = 3920;
  b.milliamps = -138;
  b.temperatureC = 29.4f;
  b.remainingMah = 958;
  b.fullMah = 1260;
  b.healthPercent = 97;
  b.minutesToEmpty = 410;
  b.minutesToFull = 0xFFFF;
  I2cDiagnostics& i2c = d->diagnostics.i2c_;
  i2c.pn532 = i2c.bq27220 = i2c.bq25896 = true;
  i2c.deviceCount = 3;

  WiFiService& w = d->wifi;
  w.state_ = WiFiService::State::kConnected;
  strcpy(w.currentSsid_, "Casa");
  strcpy(w.known_[0].ssid, "Casa");
  w.knownCount_ = 1;
  const char* const names[] = {"Casa", "Vizinho 2.4G", "Cafeteria", "IoT"};
  for (uint8_t i = 0; i < 4; ++i) {
    strcpy(w.scan_[i].ssid, names[i]);
    w.scan_[i].rssi = -54 - 9 * i;
    w.scan_[i].secure = i != 2;
    w.scan_[i].known = i == 0;
  }
  w.scanCount_ = 4;

  if (!d->gfx.begin(d->display.tft_)) abort();
  d->chat.begin(d->aiConfig, d->ai, d->chats, d->mic);
  d->aiSettings.begin(d->aiConfig, d->ai);
  d->settingsApp.setAiPage(&d->aiSettings);
  d->filesApp.begin(d->files);
  d->editor.begin(d->ai);
  d->terminal.begin(d->aiConfig, d->ai, d->chats, d->files);
  d->usbApp.begin(d->usb);
  d->usbApp.attach(&s);
  d->scriptsApp.begin(d->scripts);
  d->scriptsApp.attach(&s);
  d->agenda.begin(d->clock);
  d->signals.begin(s);
  d->toolbox.begin(s);
  d->alert.attach(&s);
  d->pcVoice.begin(d->mic, d->usb);
  d->talk.begin(d->aiConfig, d->ai, d->chats, d->mic, d->speaker);
  App* const apps[] = {&d->chat, &d->talk, &d->pcVoice, &d->phoneApp, &d->reminders, &d->terminal, &d->filesApp,
                       &d->editor, &d->scriptsApp, &d->usbApp, &d->lab, &d->system, &d->settingsApp};
  for (App* app : apps) d->home.add(app);
  d->apps.begin(s, &d->home);
  d->phone.begin(s, true);
}

// Opens the app at `index` of the dock from the home screen.
void openApp(int index) {
  home();
  back();  // first app
  turn(index);
  click();
}

// Writes on the smart keyboard like someone would: takes the word when it is
// offered, otherwise turns to the letter by the shorter way.
void write(const std::string& text) {
  const auto topKeyboard = [] { return static_cast<Keyboard*>(d->apps.top()); };
  const auto reach = [&](const std::function<bool(const SmartEntry::Item&)>& wanted) {
    Keyboard& k = *topKeyboard();
    const int size = k.entry_.ringSize();
    for (int i = 0; i < size; ++i) {
      if (!wanted(k.entry_.ringItem(static_cast<uint8_t>(i)))) continue;
      const int right = (i - k.selected_ + size) % size;
      turn(right <= size - right ? right : right - size, 120);
      if (k.selected_ != i) {
        printf("FALHA: o giro parou em %d, não em %d\n", k.selected_, i);
        ++failures;
      }
      click(160);
      return true;
    }
    return false;
  };
  for (size_t i = 0; i < text.size();) {
    size_t end = i;
    while (end < text.size() && strchr(" .,?", text[end]) == nullptr) ++end;
    const std::string word = text.substr(i, end - i);
    bool taken = false;
    for (size_t at = 0; at < word.size() && !taken;) {
      taken = word.size() > 2 && end < text.size() && reach([&](const SmartEntry::Item& item) {
        return item.word && word == topKeyboard()->entry_.word(item.index);
      });
      if (taken) break;
      const char key = WordPredictor::fold(utf8::decode(word.data(), word.size(), at));
      reach([&](const SmartEntry::Item& item) { return !item.word && item.key == key; });
    }
    i = end;
    if (i >= text.size()) break;
    const char sign = text[i++];
    if (sign == ' ' && (taken || topKeyboard()->entry_.text().back() == ' ')) continue;
    reach([&](const SmartEntry::Item& item) { return !item.word && item.key == sign; });
  }
}

void walkHome() {
  startFilm("film-boot");
  run(400);
  shot("00-ligando");
  run(500);
  shot("01-ligando");
  run(1200);
  stopFilm();
  shot("02-inicio");
  strcpy(d->settings.data().userName, "Gi");
  turn(1);
  shot("03-inicio-nome");
  startFilm("film-dock");
  turn(3, 350);
  turn(-2, 350);
  click(600);
  home();
  stopFilm();
  turn(12);
  shot("04-inicio-fim");
  d->wifi.state_ = WiFiService::State::kIdle;
  run(1100);
  shot("05-inicio-sem-wifi");
  d->wifi.state_ = WiFiService::State::kConnected;
}

void walkChat() {
  openApp(0);
  shot("10-chat-vazio-lista");
  click();
  shot("11-chat-novo");
  click();
  shot("12-teclado");
  startFilm("film-escrever");
  write("Como funciona um foguete de água?");
  stopFilm();
  shot("12-teclado-frase");
  write(" Me expl");
  shot("12-teclado-palavras");
  turn(-1);
  shot("12-teclado-palavra-escolhida");
  click();
  shot("12-teclado-depois");
  write("ca porque a agua empurra a garrafa para cima e quanto tempo o fog");
  shot("12-teclado-texto-longo");
  turn(12);
  shot("12-teclado-letra-rara");
  hold();
  shot("13-teclado-menu");
  turn(1);
  click();
  shot("13-teclado-simbolos");
  click();
  turn(1);
  shot("13-teclado-tipo");
  click();
  click();
  shot("13-teclado-grade");
  back();
  hold();
  turn(4);
  click();
  turn(-6);
  shot("13-teclado-cursor");
  click();
  home();

  Conversation c;
  c.id = "a";
  c.title = "Foguetes de água";
  c.updated = 1798650000;
  c.messages.push_back(message(ChatRole::kUser, "Como funciona um foguete de água?"));
  c.messages.push_back(message(ChatRole::kAssistant,
      "## Em poucas palavras\nO ar comprimido **empurra a água** para baixo e, pela terceira lei de Newton, o "
      "foguete sobe.\n\n- Encha *um terço* da garrafa\n- Pressurize com `4 bar`\n- Solte e afaste-se\n\n```python\n"
      "# impulso aproximado\ndef empuxo(p, area):\n    return 2 * p * area\n\nprint(empuxo(4e5, 3.8e-4))\n```\n"
      "> Use sempre óculos de proteção.\n"));
  sim::chats.push_back(c);
  Conversation e = c;
  e.id = "b";
  e.title = "Ideias para a feira de ciências";
  e.updated = 1798560000;
  sim::chats.push_back(e);
  openApp(0);
  shot("14-chat-lista");
  turn(1);
  click();
  shot("15-chat-fim");
  turn(-3);
  shot("16-chat-meio");
  turn(-12);
  shot("17-chat-topo");
  hold();
  shot("18-chat-menu");
  back();
  hold();
  turn(1);
  click();
  click();
  shot("18-codigo");
  back();
  turn(20);
  d->chat.send("E se eu usar mais água?");
  startFilm("film-pensando");
  run(900);
  shot("19-chat-pensando");
  d->ai.state_ = AiService::State::kStreaming;
  d->ai.incoming_ = "Com mais água o foguete fica mais **pesado** e sobra menos ar";
  run(400);
  d->ai.incoming_ = " comprimido, então a altura diminui. O ponto ideal costuma ficar perto de um terço.";
  run(700);
  stopFilm();
  shot("19-chat-respondendo");
  home();
  run(300);
  shot("19-inicio-ia-trabalhando");
  d->ai.reply_.text = "Pronto.";
  d->ai.state_ = AiService::State::kDone;
  run(200);
}

void walkVoice() {
  openApp(0);
  click();
  d->chat.dictate();
  run(300);
  startFilm("film-voz");
  for (int i = 0; i < 40; ++i) {
    sim::micLevel = 0.15f + 0.8f * fabsf(sinf(i * 0.7f) * sinf(i * 0.23f));
    run(64);
  }
  stopFilm();
  shot("20-voz-gravando");
  click();
  shot("21-voz-transcrevendo");
  d->ai.reply_.error = "O Gemini recusou a chave. Confira em Configurações, IA.";
  d->ai.state_ = AiService::State::kFailed;
  run(300);
  shot("22-voz-erro");
  back();
}

// Gemini's side of a spoken conversation, as LiveSession would leave it.
void geminiSays(const char* text, uint32_t ms) {
  voice::LiveSession& live = d->ai.live_;
  live.turnOpen_ = true;
  live.said_ += text;
  std::vector<int16_t> sound(24 * ms);
  for (size_t i = 0; i < sound.size(); ++i) {
    sound[i] = static_cast<int16_t>(14000 * sinf(i * 0.05f) * fabsf(sinf(i * 0.0004f)));
  }
  d->ai.speech_.write(sound.data(), sound.size() * 2);
}

void hear(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 64) {
    sim::micLevel = 0.15f + 0.8f * fabsf(sinf(t * 0.011f) * sinf(t * 0.0036f));
    run(64);
  }
  sim::micLevel = 0;
}

void expect(bool ok, const char* what) {
  if (ok) return;
  printf("FALHA: %s\n", what);
  ++failures;
}

void walkTalk() {
  openApp(1);
  shot("23-bate-papo-sem-chave");
  d->aiConfig.setKey(AiProviderId::kGemini, "simulador-0000000000000000000000000");
  turn(2);
  shot("23-bate-papo");
  click(300);
  shot("24-bate-papo-conectando");
  voice::LiveSession& live = d->ai.live_;
  live.ready_ = true;
  run(400);
  expect(d->mic.streaming(), "bate-papo: deveria estar ouvindo");
  run(5000);
  expect(d->mic.streaming(), "bate-papo: pausou antes de a pessoa falar");
  shot("24-bate-papo-sua-vez");
  startFilm("film-bate-papo");
  hear(800);
  live.heard_ = "Por que o céu fica vermelho no fim da tarde?";
  hear(900);
  shot("25-bate-papo-ouvindo");
  geminiSays("Porque a luz do sol atravessa muito mais ar quando ele está baixo. ", 3000);
  geminiSays("No caminho, o azul se espalha para os lados e sobra o vermelho e o laranja. Quanto mais poeira no ar, "
             "mais forte fica a cor. Você já viu um desses hoje?", 6000);
  run(2500);
  expect(d->speaker.playing() && !d->mic.streaming(), "bate-papo: deveria estar falando, com o microfone fechado");
  shot("26-bate-papo-falando");
  live.closeTurn();
  run(3500);
  shot("26-bate-papo-falando-fim");
  stopFilm();
  turn(-2, 100);
  shot("27-bate-papo-volume");
  run(5000);
  expect(!d->speaker.playing() && d->mic.streaming(), "bate-papo: deveria voltar a ouvir");
  expect(d->talk.saved_ && d->talk.conversation_.messages.size() == 2, "bate-papo: conversa não salva");
  // Interrupting an answer.
  live.heard_ = "Conte uma história bem comprida.";
  click(300);
  expect(!d->mic.streaming(), "bate-papo: o microfone deveria parar no clique");
  shot("28-bate-papo-pensando");
  geminiSays("Era uma vez um robô de bolso que morava dentro de uma mochila.", 8000);
  run(1500);
  click(300);
  expect(!d->speaker.playing() && d->mic.streaming() && d->ai.speech_.available() == 0, "bate-papo: não interrompeu");
  expect(live.skipping(), "bate-papo: o resto da resposta deveria ser ignorado");
  live.closeTurn();
  // Nobody speaks: it waits a minute and a half, not less.
  d->talk.activeAt_ = millis() - 88000;
  run(1000);
  expect(d->mic.streaming(), "bate-papo: pausou antes da hora");
  run(2000);
  expect(!d->mic.streaming() && d->talk.stage_ == TalkApp::Stage::kEnded, "bate-papo: deveria pausar depois do silêncio");
  click(300);
  live.ready_ = true;
  run(400);
  back();
  shot("29-bate-papo-fim");
  expect(d->ai.speech_.memory() == nullptr, "bate-papo: memória do som não liberada");
  click(300);
  live.ready_ = true;
  run(400);
  d->ai.reply_.error = "Cota do Gemini esgotada. Tente de novo mais tarde.";
  d->ai.state_ = AiService::State::kFailed;
  run(300);
  shot("29-bate-papo-caiu");
  home();
  run(300);
  expect(!d->talk.closing_ && d->ai.state() == AiService::State::kIdle, "bate-papo: não encerrou ao sair");

  // Gemini acts: a word before, two functions, the answer after.
  openApp(1);
  click(300);
  expect(d->ai.settings_.tools && (d->ai.settings_.system.find("<contexto>") != PString::npos), "bate-papo: sem as funções");
  live.ready_ = true;
  run(400);
  const auto geminiCalls = [&live](std::vector<std::pair<const char*, const char*>> calls) {
    live.calls_.clear();
    for (const auto& c : calls) {
      voice::LiveCall call;
      call.id = "id";
      call.name = c.first;
      call.input = c.second;
      live.calls_.push_back(call);
    }
    live.callsWaiting_ = true;
    live.closeTurn();
  };
  live.heard_ = "Acenda os LEDs de azul e apague o arquivo antigo.";
  geminiSays("Já vou, só confirme na tela.", 1200);
  geminiCalls({{"leds", R"({"efeito":"girar","cor":"#0000FF","segundos":20})"},
               {"apagar_arquivo", R"({"caminho":"/T-EMBED-AI/DOCUMENTS/feira.md"})"}});
  run(400);
  expect(d->speaker.playing() && !d->signals.lit(), "bate-papo: a ação deveria esperar a fala terminar");
  for (int i = 0; i < 40 && d->apps.top() == &d->talk; ++i) run(100);
  expect(d->signals.lit() && d->apps.top() != &d->talk, "bate-papo: deveria acender os LEDs e pedir confirmação");
  expect(!d->mic.streaming(), "bate-papo: microfone aberto durante a ação");
  run(700);
  shot("29-bate-papo-confirmar");
  click(300);  // Cancelar
  expect(d->apps.top() == &d->talk && live.outbox_.size() == 1, "bate-papo: deveria responder ao Gemini");
  if (!live.outbox_.empty()) {
    expect((live.outbox_[0].find("leds") != PString::npos) && (live.outbox_[0].find("recusou") != PString::npos), "bate-papo: resultados");
  }
  expect(d->talk.turn_ == TalkApp::Turn::kWaiting, "bate-papo: deveria esperar a resposta");
  shot("29-bate-papo-depois-da-acao");
  geminiSays("Os LEDs estão azuis. O arquivo ficou onde estava.", 1500);
  live.closeTurn();
  run(3500);
  expect(d->mic.streaming(), "bate-papo: deveria voltar a ouvir depois de agir");
  {
    const auto& messages = d->talk.conversation_.messages;
    expect(messages.size() == 3 && messages[1].calls.size() == 2 && messages[1].calls[0].done &&
               messages[1].calls[1].failed && messages[2].calls.empty() && messages[1].text == "Já vou, só confirme na tela.",
           "bate-papo: a conversa com ações ficou errada");
  }
  // Something that takes time, stopped with the button.
  live.heard_ = "Que cartão é este?";
  geminiCalls({{"ler_nfc", "{}"}});
  run(300);
  expect(d->talk.turn_ == TalkApp::Turn::kActing, "bate-papo: deveria estar agindo");
  shot("29-bate-papo-agindo");
  back();
  run(200);
  expect(d->talk.stage_ == TalkApp::Stage::kTalking && d->talk.turn_ == TalkApp::Turn::kWaiting &&
             live.outbox_.size() == 2 && (live.outbox_[1].find("Cancelado") != PString::npos),
         "bate-papo: o botão deveria cancelar só a ação");
  // Opening an app ends the conversation once Gemini has spoken.
  geminiCalls({{"abrir_app", R"({"app":"lembretes"})"}});
  run(300);
  geminiSays("Aqui estão os seus lembretes.", 800);
  live.closeTurn();
  run(3000);
  expect(d->apps.top() != &d->talk && d->talk.stage_ == TalkApp::Stage::kEnded && !d->mic.streaming(),
         "bate-papo: deveria abrir o app");
  // Leaving in the middle of an action.
  back();
  click(300);
  live.ready_ = true;
  run(400);
  geminiCalls({{"ler_nfc", "{}"}});
  run(300);
  home();
  run(300);
  expect(!d->toolbox.busy() && d->ai.state() == AiService::State::kIdle, "bate-papo: a ação ficou rodando");
  d->signals.stopLeds();

  // The chat reads a dictated question's answer aloud.
  openApp(0);
  click();
  d->chat.readNext_ = true;
  d->chat.send("Que horas o sol se põe?");
  run(300);
  d->ai.reply_.text = "Por volta das **18h50** em São Paulo, no fim de dezembro.";
  d->ai.state_ = AiService::State::kDone;
  run(300);
  expect(d->chat.reading_, "chat: deveria ler a resposta ditada");
  geminiSays("", 2000);
  run(500);
  shot("29-chat-lendo");
  d->ai.state_ = AiService::State::kDone;
  run(4000);
  expect(!d->chat.reading_ && !d->speaker.playing() && d->ai.speech_.memory() == nullptr, "chat: a leitura não terminou");
  hold();
  turn(2);
  shot("29-chat-menu-ouvir");
  back();
  home();
}

// The AI's side of an answer: text, then functions to run (name, arguments).
void aiAnswers(const char* text, std::vector<std::pair<const char*, const char*>> calls) {
  AiReply& reply = d->ai.reply_;
  reply.clear();
  reply.text = text;
  for (const auto& call : calls) {
    ToolCall c;
    c.name = call.first;
    c.input = call.second;
    reply.calls.push_back(c);
  }
  reply.runCalls = !calls.empty();
  reply.inputTokens = 900;
  reply.outputTokens = 60;
  d->ai.state_ = AiService::State::kDone;
  run(100);
}

const ToolCall& lastCall(size_t back = 0) {
  const PVector<ToolCall>& calls = d->chat.conversation_.messages.back().calls;
  return calls[calls.size() - 1 - back];
}

bool says(const ToolCall& call, const char* piece) { return call.result.find(piece) != PString::npos; }

// Runs one function through a chat answer and returns its result.
ToolCall runTool(const char* name, const char* input, uint32_t ms = 100) {
  d->chat.newConversation();
  d->chat.send("Faça");
  aiAnswers("", {{name, input}});
  run(ms);
  const ToolCall call = d->chat.conversation_.messages.back().calls.empty() ? ToolCall() : lastCall();
  if (d->chat.streaming_ && !d->chat.acting_) aiAnswers("Pronto.", {});
  return call;
}

void walkAgent() {
  openApp(0);
  click();
  d->chat.newConversation();
  d->chat.send("Me avise em 10 minutos para tirar o bolo e deixe os LEDs laranja girando");
  const PString& context = d->chat.conversation_.messages[0].context;
  expect(context.find("30/12/2026") != PString::npos && context.find("Gi") != PString::npos, "agente: contexto");
  run(300);
  aiAnswers("Vou marcar o aviso e acender os LEDs.",
            {{"criar_lembrete", R"({"texto":"Tirar o bolo do forno","daqui_a_minutos":10})"},
             {"leds", R"({"efeito":"girar","cor":"#FF7A20","segundos":3})"},
             {"tocar_som", R"({"sinal":"sucesso"})"}});
  run(200);
  expect(d->chat.streaming_ && !d->chat.acting_ && d->ai.busy(), "agente: deveria seguir a resposta");
  expect(d->agenda.all().size() == 1 && d->signals.lit() && says(lastCall(2), "em 10 min"), "agente: lembrete ou LEDs");
  shot("a0-agente-agindo");
  aiAnswers("Pronto: aviso você às 14h42 para tirar o bolo. Os LEDs ficam girando por alguns segundos.", {});
  run(400);
  expect(!d->chat.streaming_, "agente: a resposta deveria ter acabado");
  shot("a1-agente-pronto");
  d->chat.send("Quanto dá a soma dos 100 primeiros primos?");
  expect(d->chat.conversation_.messages.back().context.empty(), "agente: contexto repetido");
  run(200);
  aiAnswers("Vou calcular com um programa.",
            {{"rodar_codigo",
              R"x({"linguagem":"python","codigo":"primos = []\nn = 2\nwhile len(primos) < 100:\n    if all(n % p for p in primos):\n        primos.append(n)\n    n += 1\nprint(sum(primos))","objetivo":"somar os 100 primeiros primos"})x"}});
  run(600);
  expect(d->apps.top()->name() == std::string("Confirmar") && !d->scripts.running(), "agente: deveria pedir confirmação");
  shot("a2-agente-confirmar");
  turn(1);
  click();
  shot("a3-agente-ver-codigo");
  back();
  turn(1);
  shot("a4-agente-fazer");
  click(300);
  expect(d->scripts.running(), "agente: o script deveria rodar");
  shot("a5-agente-rodando");
  sim::scriptOutput = {"24133\n"};
  run(100);
  d->scripts.result_ = script_result_t();
  d->scripts.state_ = ScriptRunner::State::kFinished;
  run(200);
  expect(says(lastCall(), "24133") && !lastCall().failed, "agente: saída do script");
  aiAnswers("A soma é **24133**.", {});
  run(500);
  shot("a6-agente-resultado");

  // Saying no, and closing the screen, mean no.
  ToolCall call = runTool("apagar_arquivo", R"({"caminho":"/notas.txt"})", 700);
  expect(d->chat.acting_ && d->apps.top()->name() == std::string("Confirmar"), "agente: apagar sem perguntar");
  home();
  run(200);
  expect(says(lastCall(), "recusou") && SD.exists("/notas.txt"), "agente: o Início deveria recusar");
  aiAnswers("Tudo bem.", {});
  openApp(0);
  click();

  call = runTool("escrever_arquivo", R"({"caminho":"/T-EMBED-AI/DOCUMENTS/compras.md","conteudo":"- pão\n- leite\n"})");
  expect(!call.failed && SD.exists("/T-EMBED-AI/DOCUMENTS/compras.md"), "agente: criar arquivo");
  call = runTool("escrever_arquivo", R"({"caminho":"/T-EMBED-AI/DOCUMENTS/compras.md","conteudo":"x"})");
  expect(call.failed && says(call, "já existe"), "agente: sobrescreveu sem pedir");
  call = runTool("ler_arquivo", R"({"caminho":"/T-EMBED-AI/DOCUMENTS/compras.md"})");
  expect(says(call, "- pão\n- leite"), "agente: ler arquivo");
  call = runTool("ler_arquivo", R"({"caminho":"/T-EMBED-AI/DOCUMENTS/../CONFIG/ai.json"})");
  expect(call.failed && says(call, "reservada"), "agente: leu a pasta de ajustes");
  call = runTool("listar_arquivos", R"({"pasta":"/T-EMBED-AI"})");
  expect(says(call, "DOCUMENTS/") && !says(call, "CONFIG"), "agente: listar pasta");
  call = runTool("lembrar", R"({"fato":"Estuda para o vestibular"})");
  expect(!call.failed, "agente: memória");
  d->chat.newConversation();
  d->chat.send("Oi");
  expect(d->chat.conversation_.messages[0].context.find("vestibular") != PString::npos, "agente: memória no contexto");
  aiAnswers("Oi!", {});
  call = runTool("esquecer", R"({"trecho":"vestibular"})");
  expect(!call.failed, "agente: esquecer");
  call = runTool("ajustar_aparelho", R"({"brilho":50,"volume":30})");
  expect(d->settings.data().brightness == 8 && d->aiConfig.prefs().volume == 30, "agente: ajustes");
  d->settings.data().brightness = 16;
  for (const char* name : {"estado_do_aparelho", "listar_lembretes", "procurar_wifi", "medir_radio"}) {
    call = runTool(name, R"({"faixa":"433"})", 2500);
    printf("--- %s\n%s\n", name, call.result.c_str());
    expect(call.done && !call.failed, name);
  }
  call = runTool("criar_lembrete", R"({"texto":"x"})");
  expect(call.failed, "agente: lembrete sem hora");
  call = runTool("rm", "{}");
  expect(call.failed && says(call, "não existe"), "agente: função inventada");
  call = runTool("ler_arquivo", R"({"caminho":)");
  expect(call.failed && says(call, "INVALID_JSON"), "agente: argumentos quebrados");

  d->chat.newConversation();
  d->chat.send("Que cartão é este?");
  aiAnswers("", {{"ler_nfc", "{}"}, {"leds", R"({"efeito":"arco-iris"})"}});
  run(300);
  shot("a7-agente-nfc");
  back(200);  // cancel
  expect(!d->chat.streaming_ && says(lastCall(1), "Cancelado") && lastCall().done && lastCall().failed &&
             d->nfc.state() == Pn532::State::kOff,
         "agente: cancelar");
  shot("a8-agente-cancelado");
  d->chat.send("Abra os lembretes");
  aiAnswers("", {{"abrir_app", R"({"app":"lembretes"})"}});
  aiAnswers("Abri os lembretes.", {});
  run(600);
  expect(d->apps.top() == &d->reminders, "agente: abrir app");
  d->agenda.addAt(1798714800, agent::Repeat::kDaily, "Remédio");
  run(100);
  shot("a9-lembretes");
  click();
  turn(3);
  shot("a9-lembretes-timer");
  click();
  shot("a9-lembretes-lista");
  turn(2);
  hold();
  shot("a9-lembretes-apagar");
  home();

  // Endless functions stop by themselves.
  openApp(0);
  click();
  d->chat.send("Repita");
  int rounds = 0;
  while (d->chat.streaming_ && rounds < 40) {
    ++rounds;
    aiAnswers("", {{"listar_lembretes", "{}"}});
  }
  expect(rounds == 15 && !d->chat.conversation_.messages.back().notice.empty(), "agente: limite de passos");

  // The timer rings over whatever is open.
  sim::now += 10 * 60 * 1000;
  run(1500);
  expect(d->apps.top() == &d->alert && d->signals.lit(), "lembrete: não tocou");
  shot("aa-lembrete-tocando");
  turn(1);
  click();
  run(500);
  expect(d->apps.top() != &d->alert && !d->signals.lit(), "lembrete: não parou");
  shot("aa-lembrete-adiado");
  while (!d->agenda.all().empty()) d->agenda.remove(d->agenda.all()[0].id);
  home();
}

// The T-Embed PC program answers: `stage`, with data when there is any.
void pcSays(voice::Stage stage, const char* heard, const char* detail, const char* data = "",
            voice::DataKind kind = voice::DataKind::kText) {
  voice::Status& s = d->usb.voiceStatus_;
  s.stage = stage;
  snprintf(s.heard, sizeof(s.heard), "%s", heard);
  snprintf(s.detail, sizeof(s.detail), "%s", detail);
  d->usb.voiceData_.assign(data);
  d->usb.voiceDataKind_ = kind;
}

void walkAgentPc() {
  // From nothing: asks to turn the USB on, waits for the program, goes on.
  d->usb.active_ = d->usb.helloSeen_ = d->usb.assistantSeen_ = d->usb.assistantTasks_ = false;
  d->usb.voiceStatus_ = voice::Status();
  openApp(0);
  click();
  d->chat.newConversation();
  d->chat.send("Abra o Chrome e pesquise receita de pão");
  aiAnswers("", {{"agir_no_computador", R"({"acoes":[{"tipo":"pesquisar","texto":"receita de pão","navegador":"chrome"}]})"}});
  run(700);
  shot("b0-agente-pc-ligar");
  turn(1);
  click(400);
  expect(d->usb.active_ && d->chat.acting_, "agente no PC: ligar o USB");
  shot("b1-agente-pc-programa");
  d->usb.helloSeen_ = d->usb.assistantSeen_ = d->usb.assistantTasks_ = true;
  run(100);
  expect(sim::pcRequest == R"({"tool":"agir_no_computador","input":{"acoes":[{"tipo":"pesquisar","texto":"receita de pão","navegador":"chrome"}]}})",
         "agente no PC: pedido");
  pcSays(voice::Stage::kRunning, "", "Pesquisar “receita de pão” no Google no Chrome");
  run(300);
  shot("b2-agente-pc-fazendo");
  pcSays(voice::Stage::kDone, "Pesquisar “receita de pão” no Google no Chrome", "Pesquisar…",
         "Feito no computador: Pesquisar “receita de pão” no Google no Chrome");
  run(100);
  expect(says(lastCall(), "Feito no computador") && !lastCall().failed && lastCall().label.find("receita") != PString::npos,
         "agente no PC: resultado");
  aiAnswers("Pronto, a busca está aberta no Chrome.", {});
  run(400);
  shot("b3-agente-pc-pronto");

  // The program asks; the picture goes with the result.
  d->chat.send("O que é esse erro na minha tela?");
  aiAnswers("Vou olhar a sua tela.", {{"ver_tela_do_computador", "{}"}});
  run(100);
  pcSays(voice::Stage::kConfirm, "", "Ver a tela do computador",
         "A imagem da tela principal do computador vai para a IA, com tudo o que estiver aparecendo nela.");
  run(700);
  shot("b4-agente-pc-tela");
  expect(d->apps.top()->name() == std::string("Confirmar"), "agente no PC: deveria perguntar");
  turn(2);
  click(300);
  expect(d->usb.voiceReply_ == 1 && d->chat.acting_, "agente no PC: resposta à pergunta");
  pcSays(voice::Stage::kDone, "Ver a tela do computador", "Imagem da tela do computador.", "\xff\xd8jpeg",
         voice::DataKind::kJpeg);
  run(200);
  const ToolCall seen = lastCall();
  expect(!seen.failed && seen.image.mime == "image/jpeg" && seen.image.size == 6 && SD.exists(seen.image.path.c_str()),
         "agente no PC: imagem");
  aiAnswers("O Excel avisa que a fórmula aponta para ela mesma. Troque o intervalo **A1:A10** por **A1:A9**.", {});
  run(500);
  shot("b5-agente-pc-resposta");

  // No means no; a program that goes away closes the question.
  runTool("agir_no_computador", R"({"acoes":[{"tipo":"energia","alvo":"desligar"}]})");
  pcSays(voice::Stage::kConfirm, "", "Desligar o computador em 30 segundos", "1. Desligar o computador em 30 segundos");
  run(700);
  click(300);
  expect(lastCall().failed && says(lastCall(), "recusou") && d->usb.voiceStatus_.stage == voice::Stage::kCancelled,
         "agente no PC: recusar");
  aiAnswers("Tudo bem.", {});
  runTool("ver_tela_do_computador", "{}");
  pcSays(voice::Stage::kConfirm, "", "Ver a tela do computador", "?");
  run(700);
  pcSays(voice::Stage::kFailed, "", "O programa do computador parou de responder.");
  run(600);
  expect(d->apps.top() == &d->chat && lastCall().failed && says(lastCall(), "parou"), "agente no PC: programa fechado");
  aiAnswers("O programa fechou.", {});
  d->usb.assistantTasks_ = false;
  ToolCall call = runTool("consultar_computador", R"({"o_que":"janelas"})");
  expect(call.failed && says(call, "atualize"), "agente no PC: programa antigo");
  d->usb.helloSeen_ = d->usb.assistantSeen_ = false;
  call = runTool("consultar_computador", R"({"o_que":"janelas"})", 46000);
  expect(call.failed && says(call, "T-Embed PC"), "agente no PC: programa fechado");
  home();
}

void walkTerminal() {
  openApp(5);
  shot("30-terminal");
  d->terminal.execute("ls");
  d->terminal.execute("help");
  run(300);
  shot("31-terminal-saida");
  d->terminal.execute("ai explique grep em uma frase");
  run(400);
  shot("32-terminal-ia");
  d->ai.incoming_ = "`grep` procura **padrões de texto** em arquivos e mostra as linhas que combinam.";
  d->ai.state_ = AiService::State::kStreaming;
  run(400);
  shot("33-terminal-ia-resposta");
  d->ai.state_ = AiService::State::kDone;
  run(200);
  click();
  shot("34-terminal-clique");
  home();
}

void walkFiles() {
  openApp(6);
  shot("40-arquivos");
  turn(2);
  shot("41-arquivos");
  hold();
  shot("42-arquivos-menu");
  turn(3);
  shot("43-arquivos-menu");
  back();
  back();
  home();
  openApp(8);
  click();
  shot("45-escolher-arquivo");
  openApp(6);
  sim::cardReady = false;
  run(1100);
  shot("44-arquivos-sem-cartao");
  sim::cardReady = true;
  home();
}

void walkEditor() {
  openApp(7);
  shot("50-editor-inicio");
  home();
  d->editor.openFile("/T-EMBED-AI/SCRIPTS/PYTHON/clima.py", 3);
  d->apps.push(&d->editor);
  run(600);
  shot("51-editor");
  hold();
  shot("52-editor-menu");
  back();
  d->editor.startAi("use f-strings");
  run(400);
  shot("53-editor-ia");
  d->ai.reply_.text =
      "Troquei a formatação por f-strings.\n```python\n# Média e máxima das medições\nimport json\n\ndef ler(caminho):\n"
      "    with open(caminho) as arquivo:\n        return [float(linha) for linha in arquivo]\n\nvalores = "
      "ler(\"dados.csv\")\nmedia = sum(valores) / len(valores)\nprint(f\"Média: {media:.1f} C\")\nprint(f\"Máxima: "
      "{max(valores):.1f} C\")\n```\n";
  d->ai.state_ = AiService::State::kDone;
  run(400);
  shot("54-editor-revisao");
  turn(3);
  shot("55-editor-revisao");
  home();
  home();
}

void walkScripts() {
  openApp(8);
  shot("60-scripts");
  d->scriptsApp.runFile("/T-EMBED-AI/SCRIPTS/PYTHON/clima.py");
  run(600);
  shot("61-script-confirmar");
  click();
  sim::scriptOutput = {"Lendo dados.csv...\n", "Média: 23.4 C\n", "Máxima: 31.0 C\n"};
  run(600);
  shot("62-script-rodando");
  d->scripts.result_.status = SCRIPT_ERROR;
  d->scripts.result_.error_line = 7;
  d->scripts.result_.heap_peak = 45000;
  strcpy(d->scripts.result_.error, "NameError: name 'media' isn't defined");
  d->scripts.state_ = ScriptRunner::State::kFinished;
  run(600);
  shot("63-script-erro");
  home();
  openApp(8);
  turn(9);
  click();
  shot("64-scripts-sobre");
  home();
}

void walkUsb() {
  openApp(9);
  shot("70-usb");
  d->usb.active_ = true;
  d->usb.leds_ = 2;
  d->usb.helloSeen_ = true;
  run(1100);
  shot("71-usb-ativo");
  d->usbApp.typeText("print('oi')\nx = 1\n", 18, "do editor");
  run(600);
  shot("72-digitar");
  click();
  shot("73-digitar-menu");
  click();
  run(1200);
  shot("73-digitar-contagem");
  run(2600);
  d->usb.typed_ = 9;
  run(200);
  shot("74-digitando");
  d->usb.typeState_ = UsbService::TypeState::kDone;
  run(400);
  shot("75-digitado");
  home();
  d->usbApp.sendFile("/T-EMBED-AI/SCRIPTS/PYTHON/clima.py");
  run(600);
  shot("76-enviar");
  d->usb.status_.state = xfer::Sender::State::kSending;
  d->usb.status_.size = 287;
  d->usb.status_.confirmed = 180;
  run(300);
  shot("77-enviando");
  home();  // cancels, back to the USB app
  home();
  d->usb.leds_ = 0;
}

void voiceState(voice::Stage stage, const char* heard, const char* detail, uint8_t step = 0, uint8_t total = 0) {
  voice::Status& v = d->usb.voiceStatus_;
  v.stage = stage;
  v.step = step;
  v.total = total;
  snprintf(v.heard, sizeof(v.heard), "%s", heard);
  snprintf(v.detail, sizeof(v.detail), "%s", detail);
}

// Speaks for a moment and sends it.
void speak() {
  d->usb.voiceStatus_ = voice::Status();
  click();
  run(1500);
  click();
  run(300);
}

void walkPcVoice() {
  const char* const heard = "Abra o Chrome e pesquise receita de pão e entre no YouTube";
  d->usb.active_ = d->usb.helloSeen_ = d->usb.assistantSeen_ = false;
  openApp(2);
  shot("78-voz-pc-ligar");
  d->usb.active_ = true;
  run(1100);
  shot("78-voz-pc-programa");
  d->usb.helloSeen_ = d->usb.assistantSeen_ = true;
  run(1100);
  shot("78-voz-pc-pronto");
  click();
  run(1500);
  shot("78-voz-pc-ouvindo");
  click();
  run(300);
  voiceState(voice::Stage::kThinking, heard, "");
  run(500);
  shot("78-voz-pc-pensando");
  voiceState(voice::Stage::kRunning, heard, "Pesquisar “receita de pão” no Google no Chrome", 1, 2);
  run(500);
  shot("78-voz-pc-fazendo");
  voiceState(voice::Stage::kDone, heard,
             "Pesquisar “receita de pão” no Google no Chrome; Entrar em www.youtube.com no Chrome");
  run(1500);
  shot("78-voz-pc-pronto-feito");
  speak();
  voiceState(voice::Stage::kConfirm, "Desligue o computador", "Desligar o computador em 30 segundos");
  run(500);
  shot("78-voz-pc-confirmar");
  turn(1);
  run(300);
  shot("78-voz-pc-confirmar-sim");
  voiceState(voice::Stage::kFailed, "Abra o Fotochope", "Não achei “Fotochope” no menu Iniciar.");
  run(1500);
  shot("78-voz-pc-erro");
  d->usb.status_ = UsbService::SendStatus();
  home();
}

void walkPhone() {
  using phone::PhoneService;
  openApp(3);
  shot("88-celular-desligado");
  click();
  shot("88-celular-esperando");
  d->phone.ble_.code_ = 482913;
  shot("88-celular-codigo");
  d->phone.ble_.code_ = 0;
  d->phone.ble_.connections_ = 1;
  d->phone.greeted("Celular da Gi");
  run(2600);
  shot("88-celular-conectado");
  click();
  shot("88-celular-menu");
  back();
  for (uint32_t done = 0; done <= 1500000; done += 100000) {
    d->phone.moving("feira-de-ciencias.pdf", false, done, 2400000);
    run(100);
  }
  shot("88-celular-recebendo");
  d->phone.moving("", false, 0, 0);
  home();
  d->phone.connected_ = false;
  d->phone.turnOff();
  run(3000);
}

// The board for the app and its tests (tests/phone): the real screens and the
// real src/phone, with a TCP port in the place of Bluetooth.
int serve(int port, const char* ip) {
  sim::ip = ip;
  if (const char* rate = getenv("SIM_BLE_RATE")) sim::phoneRate = static_cast<uint32_t>(atol(rate));
  const int listener = socket(AF_INET, SOCK_STREAM, 0);
  int on = 1;
  setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(static_cast<uint16_t>(port));
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || ::listen(listener, 1) != 0) return 2;
  strcpy(d->settings.data().userName, "Gi");
  const char* why = "";
  d->phone.turnOn(why);
  run(3000);  // the greeting: a press would only skip it
  printf("Servindo na porta %d\n", port);
  fflush(stdout);
  timespec start;
  clock_gettime(CLOCK_MONOTONIC, &start);
  const uint32_t base = sim::now;
  for (;;) {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    sim::now = base + static_cast<uint32_t>((t.tv_sec - start.tv_sec) * 1000 + (t.tv_nsec - start.tv_nsec) / 1000000);
    if (sim::phoneSocket < 0) {
      const int fd = accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);  // waits: nothing happens without a phone
      if (fd < 0) return 2;
      setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
      sim::phoneSocket = fd;
      ++d->phone.ble_.connections_;
      d->phone.ble_.ready_ = true;
    }
    for (InputEventType type : sim::presses) d->apps.handle(InputEvent{type, sim::now});
    sim::presses.clear();
    d->agenda.tick();
    d->signals.tick();
    d->toolbox.tick();
    d->alert.service();
    d->chat.service();
    d->terminal.service();
    d->talk.service();
    d->apps.tick();
    d->phone.tick();
    bool busy = false;
    for (int i = 0; i < 8; ++i) busy = d->phone.serve() && i < 7;
    if (!busy) usleep(1000);
  }
}

void walkLab() {
  openApp(10);
  shot("80-lab");
  const char* const names[] = {"display", "encoder", "leds", "microfone", "som",     "nfc",
                               "cc1101",  "nrf24",   "ir",   "bateria",   "microsd"};
  for (int i = 0; i < 11; ++i) {
    openApp(10);
    turn(i);
    click();
    if (i == 1) turn(2);
    if (i == 3) {
      click(1500);
    }
    if (i == 6) {
      turn(1);
      click(1800);
    }
    char name[32];
    snprintf(name, sizeof(name), "81-lab-%s", names[i]);
    shot(name);
    if (i == 3) {
      run(5000);
      shot("82-lab-microfone-resultado");
    }
    if (i == 5) {
      d->nfc.card_.uidLength = 7;
      for (int k = 0; k < 7; ++k) d->nfc.card_.uid[k] = static_cast<uint8_t>(0x04 + k * 0x2B);
      d->nfc.cardReady_ = true;
      run(400);
      shot("83-lab-nfc-cartao");
    }
    if (i == 7) {
      click(600);
      shot("84-lab-nrf24-resultado");
    }
    home();
  }
}

void walkSystem() {
  openApp(11);
  shot("90-sistema");
  turn(9);
  shot("91-sistema");
  openApp(12);
  shot("92-configuracoes");
  turn(4);
  shot("93-configuracoes");
  openApp(12);
  click();
  shot("94-wifi");
  turn(3);
  click();
  shot("94-senha");
  turn(-1);
  click();
  shot("94-senha-tecla");
  for (int i = 0; i < 5; ++i) {
    click();
    turn(2);
    click();
  }
  shot("94-senha-digitada");
  home();
  back();
  turn(1);
  click();
  shot("95-ia");
  turn(9);
  shot("95-ia-voz");
  turn(-9);
  back();
  turn(1);
  click();
  shot("96-nome");
  home();
  openApp(12);
  turn(3);
  click();
  turn(6);
  shot("97-tela");
  d->apps.toast("Rede salva. Conectando…", theme::kGood);
  run(400);
  shot("98-aviso");
  home();
  d->wifi.state_ = WiFiService::State::kIdle;
  d->wifi.diag_.scanned = d->wifi.diag_.scanFinished = true;
  d->wifi.diag_.scanFound = 7;
  openApp(12);
  click();
  turn(8);
  click();
  shot("99-wifi-diagnostico");
}

// Pixels sent per frame in the situations that repeat the most.
void measure() {
  d->wifi.state_ = WiFiService::State::kConnected;
  openApp(12);
  TFT_eSPI& tft = d->display.tft_;
  const uint32_t frames = d->health.frames_;
  tft.pixels = 0;
  turn(1, 400);
  const uint32_t drawn = d->health.frames_ - frames;
  printf("Passo na lista: %u quadros, %.0f%% da tela por quadro\n", drawn, tft.pixels * 100.0 / drawn / (320 * 170));
  home();
  run(5000);
  tft.pixels = 0;
  const uint32_t idle = d->health.frames_;
  run(5000);
  printf("Início parado: %u quadros em 5 s, %.1f telas enviadas\n", d->health.frames_ - idle,
         tft.pixels / static_cast<double>(320 * 170));
}
}  // namespace

// Every accented letter and symbol written in the sources must exist in the
// fonts of the interface (missing glyphs are drawn as nothing).
void checkGlyphs(const char* path) {
  FILE* file = fopen(path, "rb");
  if (file == nullptr) return;
  std::string text;
  for (int c; (c = fgetc(file)) != EOF;) text += static_cast<char>(c);
  fclose(file);
  for (size_t i = 0; i < text.size();) {
    const size_t from = i;
    const uint32_t code = utf8::decode(text.data(), text.size(), i);
    for (Font font : {Font::kSmall, Font::kBody}) {
      if (code >= 0x2500 && code < 0x2580) continue;  // drawn with the monospaced font only
      if (code > 32 && !d->gfx.hasGlyph(font, code)) {
        printf("FALHA: sem o caractere %s (U+%04X) na fonte %d\n", text.substr(from, i - from).c_str(), code,
               static_cast<int>(font));
        ++failures;
      }
    }
  }
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  if (strcmp(argv[1], "--serve") == 0) {  // --serve <port> <card folder> <address of the board>
    if (argc < 5) return 2;
    signal(SIGPIPE, SIG_IGN);
    setUp(argv[3]);
    return serve(atoi(argv[2]), argv[4]);
  }
  outDir = argv[1];
  setUp(argv[2]);
  walkHome();
  walkChat();
  walkVoice();
  walkTalk();
  walkAgent();
  walkTerminal();
  walkFiles();
  walkEditor();
  walkScripts();
  walkUsb();
  walkPcVoice();
  walkPhone();
  walkAgentPc();
  walkLab();
  walkSystem();
  measure();
  if (argc > 3) checkGlyphs(argv[3]);
  if (failures > 0) {
    printf("%d falha(s)\n", failures);
    return 1;
  }
  printf("Simulador OK\n");
  return 0;
}
