import { existsSync, readdirSync, readFileSync, statSync } from "node:fs";
import { join } from "node:path";

const required = [
  "platformio.ini",
  "boards/t_embed_ai.json",
  "partitions.csv",
  "include/BoardPins.h",
  "src/main.cpp",
  "src/core/System.cpp",
  "src/services/WiFiService.cpp",
  "src/services/SerialConsole.cpp",
  "src/hardware/Battery.cpp",
  "docs/HARDWARE_AUDIT.md",
  "docs/ARCHITECTURE.md",
  "docs/BUILD.md",
  "docs/API_INTEGRATION.md",
  "data/cert/x509_crt_bundle.bin",
  "data/words/pt.bin",
  "data/words/LICENSE.md",
  "src/text/WordPredictor.cpp",
  "src/text/SmartEntry.cpp",
  "src/net/HttpsClient.cpp",
  "src/ai/AiService.cpp",
  "src/ai/ClaudeProvider.cpp",
  "src/ai/GeminiProvider.cpp",
  "src/apps/ChatApp.cpp",
  "src/services/FileOps.cpp",
  "src/editor/TextBuffer.cpp",
  "src/apps/EditorApp.cpp",
  "src/apps/FilesApp.cpp",
  "src/apps/TerminalApp.cpp",
  "src/apps/TerminalCommands.cpp",
  "src/ai/CodeBlocks.cpp",
  "src/terminal/CommandLine.cpp",
  "src/usb/KeyLayout.cpp",
  "src/usb/TransferProtocol.cpp",
  "src/usb/UsbService.cpp",
  "src/apps/UsbApp.cpp",
  "src/apps/HidTypeApp.cpp",
  "src/apps/CdcSendApp.cpp",
  "tools/tembed_receiver.py",
  "docs/USB.md",
  "src/phone/Session.cpp",
  "src/phone/PhoneService.cpp",
  "src/phone/BleLink.cpp",
  "src/phone/WifiLink.cpp",
  "src/phone/ScreenCodec.cpp",
  "src/apps/PhoneApp.cpp",
  "tests/host/test_phone.cpp",
  "docs/PHONE_APP.md",
  "src/usb/VoiceLink.cpp",
  "src/apps/PcVoiceApp.cpp",
  "src/voice/LiveSession.cpp",
  "src/voice/Codec.cpp",
  "src/apps/TalkApp.cpp",
  "tests/host/test_voice_live.cpp",
  "tests/host/test_live.py",
  "pc/tembed_pc/actions.py",
  "pc/tembed_pc/tasks.py",
  "tests/pc/test_task.py",
  "pc/Instalar.bat",
  "tools/package_pc.py",
  "docs/PC_VOICE.md",
  "src/agent/ToolSpecs.cpp",
  "src/agent/JsonArgs.cpp",
  "src/agent/Notebook.cpp",
  "src/agent/ReminderBook.cpp",
  "src/agent/Toolbox.cpp",
  "src/services/ReminderService.cpp",
  "src/apps/ConfirmApp.cpp",
  "src/apps/AlertApp.cpp",
  "src/apps/RemindersApp.cpp",
  "tests/host/test_agent.cpp",
  "tests/host/providers.sh",
  "docs/AGENT.md",
  "include/script/ScriptApi.h",
  "src/script/PythonEngine.c",
  "src/script/JsEngine.c",
  "src/script/ScriptRunner.cpp",
  "src/script/ScriptSandbox.cpp",
  "src/apps/ScriptRunApp.cpp",
  "src/apps/ScriptsApp.cpp",
  "lib/micropython/library.json",
  "lib/micropython/mpconfigport.h",
  "lib/quickjs/library.json",
  "tools/runtimes/fetch.sh",
  "tests/host/test_scripts.cpp",
  "docs/SCRIPTS.md",
  "src/lab/IrCodec.cpp",
  "src/lab/Pn532Protocol.cpp",
  "src/lab/RadioMath.cpp",
  "src/lab/AudioTools.cpp",
  "src/lab/PowerStatus.cpp",
  "src/lab/SdPattern.cpp",
  "src/hardware/Speaker.cpp",
  "src/hardware/IrTransceiver.cpp",
  "src/hardware/Pn532.cpp",
  "src/hardware/Cc1101.cpp",
  "src/hardware/Nrf24.cpp",
  "src/hardware/SdBench.cpp",
  "src/apps/lab/LabApp.cpp",
  "tests/host/test_lab.cpp",
  "docs/HARDWARE_LAB.md",
  "src/core/HealthPolicy.cpp",
  "src/core/HealthMonitor.cpp",
  "src/core/PowerPolicy.cpp",
  "src/core/PowerManager.cpp",
  "src/core/DiagReport.cpp",
  "tests/host/test_health.cpp",
  "docs/TEST_PLAN.md",
];

const absent = required.filter((file) => !existsSync(file));
if (absent.length > 0) {
  throw new Error(`Missing required files: ${absent.join(", ")}`);
}

const pins = readFileSync("include/BoardPins.h", "utf8");
const expected = [
  "kSharedPower = GPIO_NUM_15",
  "kI2cSda = GPIO_NUM_8",
  "kI2cScl = GPIO_NUM_18",
  "kDisplayCs = GPIO_NUM_41",
  "kSdCs = GPIO_NUM_13",
  "kCc1101Cs = GPIO_NUM_12",
];
for (const value of expected) {
  if (!pins.includes(value)) {
    throw new Error(`Board map does not include ${value}`);
  }
}

const config = readFileSync("platformio.ini", "utf8");
for (const value of [
  "board = t_embed_ai",
  "memory_type = qio_opi",
  "ARDUINO_USB_CDC_ON_BOOT=1",
  "    data/cert/x509_crt_bundle.bin\n    data/words/pt.bin",
]) {
  if (!config.includes(value)) {
    throw new Error(`Build configuration does not include ${value}`);
  }
}

// The board boots with the USB Serial/JTAG console (Web Flasher and serial
// console); the USB keyboard and data port are switched on at runtime only.
const board = readFileSync("boards/t_embed_ai.json", "utf8");
if (!board.includes("-DARDUINO_USB_MODE=1")) {
  throw new Error("boards/t_embed_ai.json must keep -DARDUINO_USB_MODE=1 (console at boot)");
}

// The root CA bundle must hold certificates (ESP-IDF bundle: big-endian count first).
const bundle = readFileSync("data/cert/x509_crt_bundle.bin");
if (bundle.length < 1000 || bundle.readUInt16BE(0) < 50) {
  throw new Error("data/cert/x509_crt_bundle.bin looks empty; run tools/gen_ca_bundle.py");
}

// Scripts: the stop button and the time limit rely on the VM abort, and the
// interpreter must not reach the network, the pins or the card directly
// (files go through the sandboxed host functions only).
const mpConfig = readFileSync("lib/micropython/mpconfigport.h", "utf8");
for (const [flag, value] of [
  ["MICROPY_ENABLE_VM_ABORT", 1],
  ["MICROPY_PY_MACHINE", 0],
  ["MICROPY_PY_NETWORK", 0],
  ["MICROPY_PY_SOCKET", 0],
  ["MICROPY_PY_SSL", 0],
  ["MICROPY_PY_OS", 0],
  ["MICROPY_VFS", 0],
]) {
  if (!mpConfig.includes(`#define ${flag} (${value})`)) {
    throw new Error(`lib/micropython/mpconfigport.h must define ${flag} (${value})`);
  }
}
for (const file of ["src/script/PythonEngine.c", "src/script/JsEngine.c"]) {
  const text = readFileSync(file, "utf8");
  if (/#include\s*[<"](WiFi|esp_wifi|lwip|driver\/gpio|SD|FS)/.test(text)) {
    throw new Error(`${file} must reach the board only through script_host_t`);
  }
}

// Hardware Lab: no radio transmission path may appear.
//  - CC1101: no STX (0x35) or SFSTXON (0x31) strobe, no SFTX (0x3B); config
//    registers only (no PATABLE 0x3E, no TX FIFO 0x3F/0x7F).
//  - nRF24: CE never driven high, no TX payload commands (0xA0, 0xA8, 0xB0).
//  - PN532: identification only (no InDataExchange 0x40, InCommunicateThru
//    0x42, TgInitAsTarget 0x8C).
//  - IR: frames are sent from the Lab's confirmation step only.
{
  const ccHeader = readFileSync("include/hardware/Cc1101.h", "utf8");
  const strobes = ccHeader.match(/enum Strobe[^}]*}/);
  if (!strobes) throw new Error("Cc1101.h must declare the allowed strobes in `enum Strobe`");
  for (const forbidden of ["0x31", "0x35", "0x3B"]) {
    if (strobes[0].includes(forbidden)) throw new Error(`Cc1101 must not have the ${forbidden} strobe (transmit path)`);
  }
  const cc = readFileSync("src/hardware/Cc1101.cpp", "utf8");
  if (!cc.includes("if (address >= 0x30) return;")) {
    throw new Error("Cc1101::writeRegister must refuse addresses >= 0x30 (PATABLE, FIFO)");
  }
  if (/0x3E|0x3F|0x7F|0x7E/i.test(cc)) throw new Error("Cc1101.cpp must not touch PATABLE or the TX FIFO");
  const nrf = readFileSync("src/hardware/Nrf24.cpp", "utf8");
  if (/kNrf24Ce,\s*HIGH/.test(nrf)) throw new Error("Nrf24.cpp must never drive CE high");
  if (/0xA0|0xA8|0xB0/i.test(nrf)) throw new Error("Nrf24.cpp must not contain TX payload commands");
  for (const file of ["src/hardware/Pn532.cpp", "include/lab/Pn532Protocol.h", "src/lab/Pn532Protocol.cpp"]) {
    if (/0x40\b|0x42\b|0x8C\b/i.test(readFileSync(file, "utf8"))) {
      throw new Error(`${file} must only identify cards (no data exchange or target mode)`);
    }
  }
  const sendCalls = [];
  const findSends = (dir) => {
    for (const name of readdirSync(dir)) {
      const path = join(dir, name);
      if (statSync(path).isDirectory()) findSends(path);
      else if (/\.(cpp|c|h)$/.test(name) && /ir->send\(|ir_\.send\(/.test(readFileSync(path, "utf8"))) sendCalls.push(path);
    }
  };
  findSends("src");
  if (sendCalls.length !== 1 || !sendCalls[0].endsWith("LabIr.cpp")) {
    throw new Error(`Only the Lab's IR screen may send infrared frames (found in: ${sendCalls.join(", ")})`);
  }
}

// Stability (Phase 9): the main loop is under the task watchdog, and the
// diagnostic report (meant to be shared) never reads secrets or identifiers.
{
  const monitor = readFileSync("src/core/HealthMonitor.cpp", "utf8");
  if (!monitor.includes("enableLoopWDT()")) throw new Error("HealthMonitor must put the main loop under the task watchdog");
  for (const file of ["src/core/HealthMonitor.cpp", "src/core/DiagReport.cpp", "include/core/DiagReport.h"]) {
    // Code only: comments may say what the report leaves out.
    const text = readFileSync(file, "utf8").replace(/\/\*[\s\S]*?\*\//g, "").replace(/\/\/.*$/gm, "");
    for (const secret of ["macAddress", "currentSsid", "knownSsid", "password", "apiKey", "key("]) {
      if (text.includes(secret)) throw new Error(`${file} must not read ${secret} (the report carries no secrets or identifiers)`);
    }
  }
}

// Voice commands on the computer: only the closed list of actions may run,
// so nothing heard or answered by the AI can become a command line.
{
  const code = readdirSync("pc/tembed_pc").filter((name) => name.endsWith(".py"))
    .map((name) => [name, readFileSync(join("pc/tembed_pc", name), "utf8")]);
  for (const [name, text] of code) {
    if (/shell\s*=\s*True|os\.system|\beval\(|\bexec\(/.test(text)) {
      throw new Error(`pc/tembed_pc/${name} must not run command lines or generated code`);
    }
    if (name !== "windows.py" && /subprocess|SendInput/.test(text)) {
      throw new Error(`pc/tembed_pc/${name}: only windows.py may start programs or press keys`);
    }
  }
}

// API keys must never be committed.
const keyPatterns = [/sk-ant-[A-Za-z0-9_-]{20,}/, /AIza[0-9A-Za-z_-]{35}/];
const scan = (dir) => {
  for (const name of readdirSync(dir)) {
    if (name.startsWith(".") || name === "node_modules" || name === "fonts") continue;
    const path = join(dir, name);
    if (statSync(path).isDirectory()) {
      scan(path);
    } else if (/\.(c|cpp|h|hpp|ino|ini|json|js|mjs|md|html|py|yml|csv|txt)$/.test(name)) {
      const text = readFileSync(path, "utf8");
      for (const pattern of keyPatterns) {
        if (pattern.test(text)) throw new Error(`Possible API key committed in ${path}`);
      }
    }
  }
};
scan(".");  // dot folders (.git, .pio, .github) are skipped

console.log("Project contract checks passed.");
