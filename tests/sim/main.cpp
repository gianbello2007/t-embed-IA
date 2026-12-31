// Walks through the interface as a user would, checks every frame and saves
// pictures of the panel (PPM).  Usage: sim <output folder> <card folder>
#include <SD.h>
#include <sys/stat.h>

#include "apps/AiSettingsApp.h"
#include "apps/ChatApp.h"
#include "apps/EditorApp.h"
#include "apps/FilesApp.h"
#include "apps/HardwareLabApp.h"
#include "apps/PcVoiceApp.h"
#include "apps/HomeApp.h"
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
  TalkApp talk;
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
    d->chat.service();
    d->terminal.service();
    d->talk.service();
    d->apps.tick();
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
  d->pcVoice.begin(d->mic, d->usb);
  d->talk.begin(d->aiConfig, d->ai, d->chats, d->mic, d->speaker);
  App* const apps[] = {&d->chat, &d->talk, &d->pcVoice, &d->terminal, &d->filesApp, &d->editor,     &d->scriptsApp,
                       &d->usbApp, &d->lab,      &d->system,   &d->settingsApp};
  for (App* app : apps) d->home.add(app);
  d->apps.begin(s, &d->home);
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
  turn(10);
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

void walkTerminal() {
  openApp(3);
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
  openApp(4);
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
  openApp(6);
  click();
  shot("45-escolher-arquivo");
  openApp(4);
  sim::cardReady = false;
  run(1100);
  shot("44-arquivos-sem-cartao");
  sim::cardReady = true;
  home();
}

void walkEditor() {
  openApp(5);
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
  openApp(6);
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
  openApp(6);
  turn(9);
  click();
  shot("64-scripts-sobre");
  home();
}

void walkUsb() {
  openApp(7);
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

void walkLab() {
  openApp(8);
  shot("80-lab");
  const char* const names[] = {"display", "encoder", "leds", "microfone", "som",     "nfc",
                               "cc1101",  "nrf24",   "ir",   "bateria",   "microsd"};
  for (int i = 0; i < 11; ++i) {
    openApp(8);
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
  openApp(9);
  shot("90-sistema");
  turn(9);
  shot("91-sistema");
  openApp(10);
  shot("92-configuracoes");
  turn(4);
  shot("93-configuracoes");
  openApp(10);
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
  openApp(10);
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
  openApp(10);
  click();
  turn(8);
  click();
  shot("99-wifi-diagnostico");
}

// Pixels sent per frame in the situations that repeat the most.
void measure() {
  d->wifi.state_ = WiFiService::State::kConnected;
  openApp(10);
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
  outDir = argv[1];
  setUp(argv[2]);
  walkHome();
  walkChat();
  walkVoice();
  walkTalk();
  walkTerminal();
  walkFiles();
  walkEditor();
  walkScripts();
  walkUsb();
  walkPcVoice();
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
