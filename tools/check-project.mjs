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
  "board_build.embed_files = data/cert/x509_crt_bundle.bin",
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
