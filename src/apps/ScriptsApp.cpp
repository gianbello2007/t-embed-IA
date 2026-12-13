#include "apps/ScriptsApp.h"

#include <string.h>

#include "apps/EditorApp.h"
#include "apps/FilesApp.h"
#include "core/AppManager.h"
#include "services/FileOps.h"
#include "ui/Theme.h"

namespace {

constexpr int16_t kHeaderHeight = 40;
constexpr const char* kScriptsRoot = "/T-EMBED-AI/SCRIPTS";

struct Example {
  ScriptRunner::Lang lang;
  const char* name;
  const char* source;
};

// Each example only uses what the board offers; the comments say which
// permission it needs.
const Example kExampleFiles[] = {
    {ScriptRunner::Lang::kPython, "ola.py",
     "# Primeiro script: saída, entrada pelo teclado e um laço.\n"
     "import sys\n"
     "\n"
     "nome = input(\"Como você se chama? \")\n"
     "print(\"Olá, %s!\" % (nome or \"mundo\"))\n"
     "print(\"Rodando\", sys.implementation.name, sys.version, \"em\", sys.platform)\n"
     "for n in range(1, 6):\n"
     "    print(n, \"x\", n, \"=\", n * n)\n"},
    {ScriptRunner::Lang::kPython, "leds_arco_iris.py",
     "# Arco-íris no anel de LEDs.  Antes de executar, permita \"LEDs\".\n"
     "import time\n"
     "import tembed\n"
     "\n"
     "\n"
     "def roda(pos):\n"
     "    # 0..255 vira uma cor do arco-íris\n"
     "    pos %= 256\n"
     "    if pos < 85:\n"
     "        return (255 - pos * 3, pos * 3, 0)\n"
     "    if pos < 170:\n"
     "        pos -= 85\n"
     "        return (0, 255 - pos * 3, pos * 3)\n"
     "    pos -= 170\n"
     "    return (pos * 3, 0, 255 - pos * 3)\n"
     "\n"
     "\n"
     "n = tembed.led_count()\n"
     "print(\"LEDs:\", n)\n"
     "for passo in range(128):\n"
     "    for i in range(n):\n"
     "        r, g, b = roda(i * 256 // n + passo * 4)\n"
     "        tembed.led(i, r, g, b)\n"
     "    time.sleep_ms(30)\n"
     "tembed.leds_off()\n"
     "print(\"Fim\")\n"},
    {ScriptRunner::Lang::kPython, "arquivos.py",
     "# Conta quantas vezes o script rodou, num arquivo da própria pasta.\n"
     "# Antes de executar, escolha Arquivos: \"ler e gravar na pasta\".\n"
     "import json\n"
     "import os\n"
     "import time\n"
     "\n"
     "ARQUIVO = \"contador.json\"\n"
     "dados = {\"execucoes\": 0, \"ultima\": None}\n"
     "if os.path.exists(ARQUIVO):\n"
     "    with open(ARQUIVO) as f:\n"
     "        dados = json.load(f)\n"
     "\n"
     "dados[\"execucoes\"] += 1\n"
     "t = time.localtime()\n"
     "dados[\"ultima\"] = \"%02d/%02d/%04d %02d:%02d\" % (t[2], t[1], t[0], t[3], t[4])\n"
     "with open(ARQUIVO, \"w\") as f:\n"
     "    json.dump(dados, f)\n"
     "\n"
     "print(\"Execuções:\", dados[\"execucoes\"])\n"
     "print(\"Arquivos nesta pasta:\")\n"
     "for nome in sorted(os.listdir()):\n"
     "    print(\" -\", nome, os.path.getsize(nome), \"bytes\")\n"},
    {ScriptRunner::Lang::kPython, "primos.py",
     "# Crivo de Eratóstenes e um número grande: mede o tempo.\n"
     "import time\n"
     "\n"
     "limite = int(input(\"Primos até (ex.: 50000): \") or \"50000\")\n"
     "inicio = time.ticks_ms()\n"
     "crivo = bytearray(b\"\\x01\" * (limite + 1))\n"
     "crivo[0] = crivo[1] = 0\n"
     "i = 2\n"
     "while i * i <= limite:\n"
     "    if crivo[i]:\n"
     "        for j in range(i * i, limite + 1, i):\n"
     "            crivo[j] = 0\n"
     "    i += 1\n"
     "total = sum(crivo)\n"
     "ms = time.ticks_diff(time.ticks_ms(), inicio)\n"
     "print(\"%d primos até %d em %d ms\" % (total, limite, ms))\n"
     "print(\"2 ** 200 =\", 2 ** 200)\n"},
    {ScriptRunner::Lang::kJavaScript, "ola.js",
     "// Primeiro script: saída, entrada pelo teclado e um laço.\n"
     "const nome = prompt(\"Como você se chama?\");\n"
     "console.log(`Olá, ${nome || \"mundo\"}!`);\n"
     "for (let n = 1; n <= 5; n++) {\n"
     "  console.log(n, \"x\", n, \"=\", n * n);\n"
     "}\n"
     "console.log({ linguagem: \"JavaScript\", motor: \"QuickJS\", lista: [1, 2, 3] });\n"},
    {ScriptRunner::Lang::kJavaScript, "leds.js",
     "// Uma luz que corre pelo anel.  Antes de executar, permita \"LEDs\".\n"
     "const n = tembed.ledCount();\n"
     "for (let volta = 0; volta < 6; volta++) {\n"
     "  for (let i = 0; i < n; i++) {\n"
     "    tembed.ledsOff();\n"
     "    tembed.led(i, 232, 130, 90);\n"
     "    tembed.led((i + n - 1) % n, 40, 20, 12);\n"
     "    sleep(60);\n"
     "  }\n"
     "}\n"
     "tembed.ledsOff();\n"
     "console.log(\"Fim\");\n"},
    {ScriptRunner::Lang::kJavaScript, "arquivos.js",
     "// Anota a data em um diário da própria pasta e mostra as últimas linhas.\n"
     "// Antes de executar, escolha Arquivos: \"ler e gravar na pasta\".\n"
     "const ARQUIVO = \"diario.txt\";\n"
     "fs.appendFile(ARQUIVO, new Date().toISOString() + \"\\n\");\n"
     "const linhas = fs.readFile(ARQUIVO).trim().split(\"\\n\");\n"
     "console.log(`${linhas.length} entrada(s); as últimas:`);\n"
     "for (const l of linhas.slice(-5)) console.log(\" -\", l);\n"
     "console.log(\"Nesta pasta:\", fs.list().sort());\n"},
    {ScriptRunner::Lang::kJavaScript, "async.js",
     "// Promessas, async/await e timers no laço de eventos do QuickJS.\n"
     "const espera = (ms) => new Promise((ok) => setTimeout(ok, ms));\n"
     "\n"
     "async function contagem() {\n"
     "  for (let i = 3; i > 0; i--) {\n"
     "    console.log(i, \"...\");\n"
     "    await espera(500);\n"
     "  }\n"
     "  return \"pronto\";\n"
     "}\n"
     "\n"
     "let ticks = 0;\n"
     "const id = setInterval(() => ticks++, 100);\n"
     "contagem().then((r) => {\n"
     "  clearInterval(id);\n"
     "  console.log(r, \"- o intervalo rodou\", ticks, \"vezes\");\n"
     "});\n"},
};

const char* const kAboutLines[] = {
    "#Motores",
    "",  // filled with the versions
    "Executam no aparelho, em uma tarefa separada.",
    "Nada é executado sem a tela de confirmação, e",
    "código gerado pela IA nunca roda sozinho.",
    "",
    "#Limites",
    "Memória do interpretador na PSRAM (256 KB a 2 MB).",
    "Pilha de 32 KB; recursão profunda vira erro.",
    "Tempo máximo de 10 s a 30 min, ou sem limite.",
    "O botão para o script a qualquer momento.",
    "",
    "#Permissões",
    "Arquivos: só a pasta do script e as subpastas.",
    "Fora de SCRIPTS, a pasta da linguagem.",
    "LEDs: só com \"LEDs\" permitido.",
    "Sem rede, Wi-Fi, chaves de API, rádio ou GPIO.",
    "",
    "#Python",
    "print, input, open, os, json, re, math, random,",
    "time, struct, collections, heapq, binascii e",
    "tembed (LEDs, permissões).",
    "",
    "#JavaScript",
    "console, prompt, sleep, setTimeout/setInterval,",
    "Promise e async/await, fs (arquivos) e tembed.",
    "",
    "#C++",
    "Só como código-fonte: editar, mandar à IA e",
    "enviar por USB.  Não há compilador no aparelho.",
};
constexpr int16_t kAboutLineHeight = 15;

bool scriptName(const char* name) {
  ScriptRunner::Lang lang;
  return ScriptRunner::langForPath(name, lang);
}

}  // namespace

void ScriptsApp::begin(ScriptRunner& runner) {
  runner_ = &runner;
  runApp_.begin(runner);
}

const char* ScriptsApp::title() const {
  return page_ == Page::kAbout ? "Sobre os scripts" : "Scripts";
}

void ScriptsApp::onEnter() {
  page_ = Page::kMain;
  prefsChanged_ = false;
  list_.reset(kRowCount);
}

void ScriptsApp::onResume() {
  invalidate();
}

void ScriptsApp::onExit() {
  if (prefsChanged_) runner_->savePrefs();
  prefsChanged_ = false;
}

bool ScriptsApp::runFile(const char* path) {
  ScriptRunner::Job job;
  if (!ScriptRunner::langForPath(path, job.lang)) {
    services_->apps->toast("Só scripts .py e .js podem ser executados", theme::kWarning, 2400);
    return false;
  }
  FileOps* ops = services_->files;
  DirEntry entry;
  if (ops == nullptr || !ops->stat(path, entry) || entry.directory) {
    services_->apps->toast("Arquivo não encontrado", theme::kError);
    return false;
  }
  if (entry.size > kMaxSourceBytes) {
    services_->apps->toast("Script acima de 256 KB", theme::kWarning);
    return false;
  }
  if (!ops->readText(path, job.source, kMaxSourceBytes)) {
    services_->apps->toast("Erro ao ler o arquivo", theme::kError);
    return false;
  }
  if (memchr(job.source.data(), '\0', job.source.size()) != nullptr) {
    services_->apps->toast("Arquivo binário: não é um script", theme::kWarning);
    return false;
  }
  job.name.assign(paths::base(path));
  job.folder = paths::parent(path);
  job.path.assign(path);
  runJob(std::move(job));
  return true;
}

void ScriptsApp::runJob(ScriptRunner::Job&& job) {
  if (services_->apps->contains(&runApp_)) {
    services_->apps->toast("Feche o script aberto primeiro", theme::kWarning);
    return;
  }
  runApp_.open(std::move(job));
  services_->apps->push(&runApp_);
}

// ------------------------------------------------------------------ rows

ListRow ScriptsApp::row(uint16_t index, char* scratch, size_t size) {
  const ScriptRunner::Prefs& p = runner_->prefs();
  ListRow r;
  r.hasIcon = true;
  switch (static_cast<Row>(index)) {
    case kRunFile:
      r.title = "Executar script…";
      r.icon = Icon::kPlay;
      r.titleColor = theme::kAccent;
      r.chevron = true;
      break;
    case kNewPython:
      r.title = "Novo script Python";
      r.icon = Icon::kCode;
      r.detail = ".py";
      break;
    case kNewJs:
      r.title = "Novo script JavaScript";
      r.icon = Icon::kCode;
      r.detail = ".js";
      break;
    case kExamples:
      r.title = "Instalar exemplos";
      r.icon = Icon::kFolder;
      snprintf(scratch, size, "%u arquivos", static_cast<unsigned>(sizeof(kExampleFiles) / sizeof(kExampleFiles[0])));
      r.detail = scratch;
      break;
    case kFolder:
      r.title = "Pasta SCRIPTS";
      r.icon = Icon::kFolder;
      r.detail = "gerenciar";
      r.chevron = true;
      break;
    case kFiles:
      r.title = "Arquivos (padrão)";
      r.icon = Icon::kFolder;
      r.detail = ScriptRunner::filesLabel(p.files);
      r.detailColor = p.files == ScriptSandbox::Files::kReadWrite ? theme::kWarning : 0;
      break;
    case kLeds:
      r.title = "LEDs (padrão)";
      r.icon = Icon::kLab;
      r.detail = p.leds ? "permitir" : "não";
      break;
    case kTimeout:
      r.title = "Tempo máximo";
      r.icon = Icon::kSettings;
      ScriptRunner::timeoutLabel(p.timeout, scratch, size);
      r.detail = scratch;
      break;
    case kMemory: {
      r.title = "Memória";
      r.icon = Icon::kSystem;
      const unsigned kb = ScriptRunner::kHeapKb[p.heap];
      if (kb >= 1024) {
        snprintf(scratch, size, "%u MB", kb / 1024);
      } else {
        snprintf(scratch, size, "%u KB", kb);
      }
      r.detail = scratch;
      break;
    }
    case kAbout:
      r.title = "Sobre e limites";
      r.icon = Icon::kInfo;
      r.chevron = true;
      break;
  }
  return r;
}

void ScriptsApp::activate(Row row) {
  ScriptRunner::Prefs& p = runner_->prefs();
  switch (row) {
    case kRunFile:
      chooseFile();
      return;
    case kNewPython:
      newScript(ScriptRunner::Lang::kPython);
      return;
    case kNewJs:
      newScript(ScriptRunner::Lang::kJavaScript);
      return;
    case kExamples:
      installExamples();
      return;
    case kFolder:
      if (services_->filesApp != nullptr && !services_->apps->contains(services_->filesApp)) {
        services_->filesApp->openAt(kScriptsRoot);
        services_->apps->push(services_->filesApp);
      }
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
    case kAbout:
      page_ = Page::kAbout;
      aboutTop_ = 0;
      invalidate();
      return;
  }
  prefsChanged_ = true;
  invalidate();
}

void ScriptsApp::chooseFile() {
  if (services_->files == nullptr || !services_->files->available()) {
    services_->apps->toast("Insira um MicroSD", theme::kWarning);
    return;
  }
  picker_.open("Executar script", kScriptsRoot, [](const char* name) { return scriptName(name); },
               [this](const PString& path, uint32_t) { runFile(path.c_str()); });
  services_->apps->push(&picker_);
}

void ScriptsApp::newScript(ScriptRunner::Lang lang) {
  FileOps* ops = services_->files;
  if (ops == nullptr || !ops->available()) {
    services_->apps->toast("Insira um MicroSD", theme::kWarning);
    return;
  }
  if (services_->editorApp == nullptr) return;
  Keyboard::Options options;
  options.prompt = "Nome do script";
  options.initial = lang == ScriptRunner::Lang::kPython ? "script.py" : "script.js";
  options.maxBytes = 96;
  options.okLabel = "Criar";
  keyboard_.open(options, [this, lang](bool accepted, const String& text) {
    if (!accepted || text.length() == 0) return;
    PString name(text.c_str());
    ScriptRunner::Lang typed;
    if (!ScriptRunner::langForPath(name.c_str(), typed)) {
      name += '.';
      name += ScriptRunner::extension(lang);
      typed = lang;
    }
    if (!paths::validName(name.c_str())) {
      services_->apps->toast("Nome inválido", theme::kError);
      return;
    }
    FileOps* files = services_->files;
    const char* folder = ScriptRunner::defaultFolder(typed);
    if (!files->exists(folder)) files->makeDirectory(folder);
    const PString unique = files->uniqueName(folder, name.c_str());
    const PString path = paths::join(folder, unique.c_str());
    const char* body = typed == ScriptRunner::Lang::kPython
                           ? "# Script Python criado no T-Embed AI\n\nprint(\"Olá do T-Embed AI\")\n"
                           : "// Script JavaScript criado no T-Embed AI\n\nconsole.log(\"Olá do T-Embed AI\");\n";
    if (!files->createFile(path.c_str(), body)) {
      services_->apps->toast("Não foi possível criar o arquivo", theme::kError);
      return;
    }
    services_->editorApp->openFile(path.c_str(), 3);
    services_->apps->push(services_->editorApp);
  });
  services_->apps->push(&keyboard_);
}

void ScriptsApp::installExamples() {
  FileOps* ops = services_->files;
  if (ops == nullptr || !ops->available()) {
    services_->apps->toast("Insira um MicroSD", theme::kWarning);
    return;
  }
  unsigned written = 0;
  unsigned kept = 0;
  unsigned failed = 0;
  for (const Example& example : kExampleFiles) {
    const char* folder = ScriptRunner::defaultFolder(example.lang);
    if (!ops->exists(folder)) ops->makeDirectory(folder);
    const PString path = paths::join(folder, example.name);
    if (ops->exists(path.c_str())) {
      ++kept;  // never overwrite what the user may have changed
      continue;
    }
    if (ops->writeText(path.c_str(), example.source, strlen(example.source))) {
      ++written;
    } else {
      ++failed;
    }
  }
  char message[64];
  if (failed > 0) {
    snprintf(message, sizeof(message), "%u gravados, %u falharam", written, failed);
    services_->apps->toast(message, theme::kError, 2600);
  } else if (written == 0) {
    services_->apps->toast("Os exemplos já estão em SCRIPTS", theme::kTextMuted, 2200);
  } else {
    snprintf(message, sizeof(message), "%u exemplos em SCRIPTS%s", written, kept > 0 ? " (outros mantidos)" : "");
    services_->apps->toast(message, theme::kGood, 2400);
  }
}

// ------------------------------------------------------------------ input

bool ScriptsApp::handle(const InputEvent& event) {
  if (page_ == Page::kAbout) {
    const int16_t total = static_cast<int16_t>(sizeof(kAboutLines) / sizeof(kAboutLines[0]));
    const int16_t visible = (theme::kContentHeight - 8) / kAboutLineHeight;
    switch (event.type) {
      case InputEventType::kRotateClockwise:
        if (aboutTop_ + visible < total) ++aboutTop_;
        invalidate();
        return true;
      case InputEventType::kRotateCounterClockwise:
        if (aboutTop_ > 0) --aboutTop_;
        invalidate();
        return true;
      case InputEventType::kPrimaryClick:
      case InputEventType::kBackClick:
        page_ = Page::kMain;
        invalidate();
        return true;
      default:
        return event.type != InputEventType::kBackLongPress;
    }
  }
  if (list_.handle(event)) {
    invalidate();
    return true;
  }
  if (event.type == InputEventType::kPrimaryClick && list_.selected() < kRowCount) {
    activate(static_cast<Row>(list_.selected()));
    return true;
  }
  return false;
}

// ------------------------------------------------------------------ drawing

void ScriptsApp::drawHeader(Gfx& gfx) {
  const int16_t y = theme::kContentTop + 4;
  gfx.card(6, y, theme::kWidth - 12, kHeaderHeight - 6, theme::kSurface, theme::kBorder);
  gfx.icon(Icon::kPlay, 24, y + 17, 18, theme::kAccent, theme::kSurface);
  gfx.text("Python e JavaScript", 40, y + 3, Font::kBold, theme::kText);
  char line[96];
  snprintf(line, sizeof(line), "%s · %s", script_python_version(), script_js_version());
  gfx.textFit(line, 40, y + 19, theme::kWidth - 56, Font::kSmall, theme::kTextMuted);
}

void ScriptsApp::drawAbout(Gfx& gfx) {
  const int16_t total = static_cast<int16_t>(sizeof(kAboutLines) / sizeof(kAboutLines[0]));
  int16_t y = theme::kContentTop + 4;
  for (int16_t i = aboutTop_; i < total && y + kAboutLineHeight <= theme::kHeight; ++i) {
    const char* text = kAboutLines[i];
    char versions[96];
    Font font = Font::kSmall;
    uint16_t color = theme::kTextMuted;
    if (i == 1) {
      snprintf(versions, sizeof(versions), "%s e %s", script_python_version(), script_js_version());
      text = versions;
      color = theme::kText;
    } else if (text[0] == '#') {  // heading
      ++text;
      font = Font::kBold;
      color = theme::kAccent;
    }
    gfx.textFit(text, 10, y, theme::kWidth - 26, font, color);
    y += kAboutLineHeight;
  }
  const int16_t visible = (theme::kContentHeight - 8) / kAboutLineHeight;
  gfx.scrollbar(theme::kWidth - 6, theme::kContentTop + 4, theme::kContentHeight - 8, total, visible, aboutTop_);
}

void ScriptsApp::draw(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  if (page_ == Page::kAbout) {
    drawAbout(gfx);
    return;
  }
  drawHeader(gfx);
  list_.draw(gfx, theme::kContentTop + kHeaderHeight, theme::kContentHeight - kHeaderHeight,
             [this](uint16_t i, char* s, size_t n) {
               s[0] = '\0';
               return row(i, s, n);
             });
}

bool ScriptsApp::animating() const {
  return list_.animating();
}
