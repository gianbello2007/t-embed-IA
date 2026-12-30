// esptool-js is the Espressif Web Serial implementation, pinned to one
// version (ESPTOOL_JS below) so a new release on the CDN never changes how the
// board is written.
const ESPTOOL_JS = "0.7.1";
let ESPLoader;
let Transport;

const elements = {
  browserNotice: document.querySelector("#browserNotice"),
  connect: document.querySelector("#connectButton"),
  disconnect: document.querySelector("#disconnectButton"),
  connectionState: document.querySelector("#connectionState"),
  chipInfo: document.querySelector("#chipInfo"),
  releaseVersion: document.querySelector("#releaseVersion"),
  releaseSummary: document.querySelector("#releaseSummary"),
  releaseFiles: document.querySelector("#releaseFiles"),
  flashRelease: document.querySelector("#flashReleaseButton"),
  flashDiagnostic: document.querySelector("#flashDiagnosticButton"),
  flashWifiTest: document.querySelector("#flashWifiTestButton"),
  releaseErase: document.querySelector("#releaseErase"),
  downloads: document.querySelector("#releaseDownloads"),
  flashManual: document.querySelector("#flashManualButton"),
  manualFiles: document.querySelector("#manualFiles"),
  eraseAll: document.querySelector("#eraseAll"),
  clearLog: document.querySelector("#clearLogButton"),
  log: document.querySelector("#log"),
  progress: document.querySelector("#progressValue"),
  progressText: document.querySelector("#progressText"),
  workflow: [...document.querySelectorAll(".step")],
  wifiForm: document.querySelector("#wifiForm"),
  wifiSsid: document.querySelector("#wifiSsid"),
  wifiPassword: document.querySelector("#wifiPassword"),
  wifiButtons: [...document.querySelectorAll("#wifiForm button, #aiForm button")],
  aiForm: document.querySelector("#aiForm"),
  aiProvider: document.querySelector("#aiProvider"),
  aiKey: document.querySelector("#aiKey"),
};

const state = {
  transport: null,
  loader: null,
  connected: false,
  busy: false,
  release: null,
};

function log(message) {
  const timestamp = new Date().toLocaleTimeString("pt-BR", { hour12: false });
  elements.log.textContent += `\n[${timestamp}] ${String(message).trim()}`;
  elements.log.scrollTop = elements.log.scrollHeight;
}

function setConnection(connected, detail = "") {
  state.connected = connected;
  elements.connectionState.textContent = connected ? "Conectado" : "Desconectado";
  elements.connectionState.classList.toggle("connected", connected);
  elements.connect.disabled = connected || state.busy;
  elements.disconnect.disabled = !connected || state.busy;
  elements.chipInfo.textContent = detail || (connected ? "Placa conectada." : "Aguardando uma conexão.");
  updateActions();
}

function setBusy(busy, label = "") {
  state.busy = busy;
  elements.connect.disabled = busy || state.connected;
  elements.disconnect.disabled = busy || !state.connected;
  elements.flashRelease.disabled = busy || !state.connected || !state.release?.available;
  elements.flashDiagnostic.disabled = busy || !state.connected || !state.release?.diagnosticAvailable;
  elements.flashWifiTest.disabled = busy || !state.connected || !state.release?.wifiTestAvailable;
  elements.flashManual.disabled = busy || !state.connected || getManualFiles().length === 0;
  if (label) elements.progressText.textContent = label;
}

function setProgress(percent, label) {
  const safePercent = Math.max(0, Math.min(100, percent));
  elements.progress.style.width = `${safePercent}%`;
  elements.progressText.textContent = label || `${safePercent.toFixed(0)}%`;
}

function setStep(stepNumber) {
  elements.workflow.forEach((step) => step.classList.toggle("is-current", Number(step.dataset.step) === stepNumber));
}

function terminal() {
  return {
    clean() {},
    writeLine(data) { log(data); },
    write(data) { log(data); },
  };
}

function parseOffset(value) {
  const normalized = value.trim().toLowerCase();
  const isHex = /^0x[\da-f]+$/.test(normalized);
  const isDecimal = /^\d+$/.test(normalized);
  if (!isHex && !isDecimal) throw new Error(`Offset inválido: ${value}`);
  const offset = Number.parseInt(normalized, isHex ? 16 : 10);
  if (!Number.isSafeInteger(offset) || offset < 0 || offset % 0x1000 !== 0) {
    throw new Error(`Offset deve ser positivo e alinhado a 0x1000: ${value}`);
  }
  return offset;
}

function getManualFiles() {
  return [...elements.manualFiles.querySelectorAll(".manual-row:not(.manual-head)")]
    .map((row) => ({
      addressInput: row.querySelector('input[type="text"]'),
      input: row.querySelector('input[type="file"]'),
      label: row.querySelector("span").textContent.trim(),
    }))
    .filter((row) => row.input.files.length > 0)
    .map((row) => ({ file: row.input.files[0], address: parseOffset(row.addressInput.value), label: row.label }));
}

function updateActions() {
  const hasManualFiles = (() => {
    try { return getManualFiles().length > 0; } catch { return false; }
  })();
  elements.flashRelease.disabled = state.busy || !state.connected || !state.release?.available;
  elements.flashDiagnostic.disabled = state.busy || !state.connected || !state.release?.diagnosticAvailable;
  elements.flashWifiTest.disabled = state.busy || !state.connected || !state.release?.wifiTestAvailable;
  elements.flashManual.disabled = state.busy || !state.connected || !hasManualFiles;
}

const hasHashes = (files) => Array.isArray(files) && files.length > 0 &&
  files.every((file) => typeof file.sha256 === "string" && /^[a-f\d]{64}$/i.test(file.sha256));

function downloadLink(item, label) {
  const link = document.createElement("a");
  link.href = `firmware/${item.path}`;
  link.download = item.name;
  link.textContent = label;
  return link;
}

function renderRelease(manifest) {
  elements.releaseFiles.textContent = "";
  elements.downloads.textContent = "";
  const available = manifest?.available === true && hasHashes(manifest.files);
  const diagnosticAvailable = available && hasHashes(manifest.diagnostic?.files);
  const wifiTestAvailable = available && hasHashes(manifest.wifiTest?.files);
  state.release = { ...manifest, available, diagnosticAvailable, wifiTestAvailable };
  elements.releaseVersion.textContent = available ? `v${manifest.version}` : "Sem release";
  elements.releaseVersion.classList.toggle("ready", available);
  elements.releaseSummary.textContent = available
    ? manifest.notes || "Pacote verificado disponível para a T-Embed AI."
    : manifest?.reason || "Nenhum binário de release foi publicado ainda. Compile e empacote antes de gravar.";

  for (const item of manifest?.files || []) {
    const row = document.createElement("li");
    const filename = document.createElement("span");
    const offset = document.createElement("span");
    filename.textContent = item.name;
    offset.textContent = item.address;
    row.append(filename, offset);
    elements.releaseFiles.append(row);
  }

  // One-file images for other flashers (offset 0x0).
  if (available && manifest.merged?.sha256) {
    const item = document.createElement("li");
    item.append(downloadLink(manifest.merged, "Imagem única da T-Embed AI"), " (gravar em 0x0)");
    elements.downloads.append(item);
  }
  if (diagnosticAvailable && manifest.diagnostic.merged?.sha256) {
    const item = document.createElement("li");
    item.append(downloadLink(manifest.diagnostic.merged, "Imagem única do teste de tela"), " (gravar em 0x0)");
    elements.downloads.append(item);
  }
  if (wifiTestAvailable && manifest.wifiTest.merged?.sha256) {
    const item = document.createElement("li");
    item.append(downloadLink(manifest.wifiTest.merged, "Imagem única do teste de Wi-Fi"), " (gravar em 0x0, sem apagar a flash)");
    elements.downloads.append(item);
  }
  elements.downloads.hidden = elements.downloads.childElementCount === 0;
  updateActions();
}

async function loadManifest() {
  try {
    const response = await fetch("firmware/manifest.json", { cache: "no-store" });
    if (!response.ok) throw new Error(`manifesto retornou HTTP ${response.status}`);
    const manifest = await response.json();
    if (manifest.board !== "t_embed_ai" || manifest.chip !== "ESP32-S3") {
      throw new Error("manifesto não corresponde à T-Embed AI / ESP32-S3");
    }
    renderRelease(manifest);
    log(manifest.available ? `Release v${manifest.version} encontrada.` : "Manifesto carregado: nenhuma release disponível.");
  } catch (error) {
    renderRelease({ available: false, reason: "Manifesto de release indisponível. Sirva esta pasta por HTTP/HTTPS." });
    log(`Não foi possível carregar o manifesto: ${error.message}`);
  }
}

async function connect() {
  if (!navigator.serial) {
    elements.browserNotice.hidden = false;
    return;
  }
  try {
    setBusy(true, "Conectando");
    log("Solicitando porta serial…");
    const port = await navigator.serial.requestPort();
    const transport = new Transport(port, true);
    const loader = new ESPLoader({
      transport,
      baudrate: 115200,
      terminal: terminal(),
      serialOptions: { bufferSize: 65536 },
    });
    const chip = await loader.main();
    if (!/esp32-s3/i.test(chip)) {
      await transport.disconnect();
      throw new Error(`Placa incompatível: detectada ${chip}; esperado ESP32-S3.`);
    }
    state.transport = transport;
    state.loader = loader;
    setConnection(true, `Detectado: ${chip} · ROM a 115200 baud.`);
    setStep(2);
    log(`Conectado a ${chip}.`);
  } catch (error) {
    setConnection(false, "Não foi possível conectar à placa.");
    log(`Erro de conexão: ${error.message || error}`);
  } finally {
    setBusy(false, state.connected ? "Conectado" : "Pronto");
  }
}

async function disconnect() {
  try {
    if (state.transport) await state.transport.disconnect();
    log("Porta serial desconectada.");
  } catch (error) {
    log(`Aviso ao desconectar: ${error.message || error}`);
  } finally {
    state.transport = null;
    state.loader = null;
    setConnection(false);
    setStep(1);
  }
}

async function firmwareFileFromUrl(item) {
  const response = await fetch(`firmware/${item.path}`, { cache: "no-store" });
  if (!response.ok) throw new Error(`Não foi possível baixar ${item.name} (HTTP ${response.status}).`);
  const buffer = await response.arrayBuffer();
  const digest = await crypto.subtle.digest("SHA-256", buffer);
  const actualHash = [...new Uint8Array(digest)].map((byte) => byte.toString(16).padStart(2, "0")).join("");
  if (actualHash.toLowerCase() !== item.sha256.toLowerCase()) {
    throw new Error(`Checksum inválido para ${item.name}. A imagem não será gravada.`);
  }
  return { data: new Uint8Array(buffer), address: parseOffset(item.address), label: item.name };
}

async function flash(files, eraseAll) {
  if (!state.connected || !state.loader) throw new Error("Conecte uma T-Embed ESP32-S3 antes de gravar.");
  if (files.length === 0) throw new Error("Selecione ao menos um arquivo de firmware.");
  const addresses = new Set();
  for (const item of files) {
    if (addresses.has(item.address)) throw new Error(`Há dois arquivos no offset 0x${item.address.toString(16)}.`);
    addresses.add(item.address);
  }

  const totalBytes = files.reduce((sum, item) => sum + item.data.length, 0);
  const starts = files.reduce((accumulator, item, index) => {
    accumulator[index] = index === 0 ? 0 : accumulator[index - 1] + files[index - 1].data.length;
    return accumulator;
  }, []);

  setBusy(true, "Preparando");
  setStep(3);
  setProgress(0, "0%");
  log(`Iniciando gravação de ${files.length} arquivo(s), ${Math.ceil(totalBytes / 1024)} KB.`);
  try {
    await state.loader.writeFlash({
      fileArray: files.map(({ data, address }) => ({ data, address })),
      // "keep": the bootloader header written by PlatformIO (DIO, 80 MHz,
      // 16 MB; its second stage switches to QIO) goes to the flash as built,
      // as esptool's default and every working flasher for this board do.
      // Forcing "qio" rewrote byte 2 of the header and left its SHA-256
      // digest stale.
      flashSize: "keep",
      flashMode: "keep",
      flashFreq: "keep",
      eraseAll,
      compress: true,
      reportProgress(fileIndex, written, total) {
        const progress = ((starts[fileIndex] + written) / totalBytes) * 100;
        setProgress(progress, `${progress.toFixed(0)}%`);
        if (written === total) log(`${files[fileIndex].label || `arquivo ${fileIndex + 1}`} gravado.`);
      },
    });
    setProgress(100, "100%");
    log("Verificação da gravação concluída pelo esptool-js.");
    await state.loader.after("hard_reset");
    log("Reset aplicado. A tela deve acender em poucos segundos.");
    log("Se continuar apagada, aperte o botão RST da placa (ou desligue e ligue) e use \"Reiniciar placa e ver log\".");
  } catch (error) {
    log(`Falha na gravação: ${error.message || error}`);
    throw error;
  } finally {
    setBusy(false, "Concluído");
  }
}

elements.connect.addEventListener("click", connect);
elements.disconnect.addEventListener("click", disconnect);
elements.clearLog.addEventListener("click", () => { elements.log.textContent = "Registro limpo."; });
elements.manualFiles.addEventListener("change", updateActions);
elements.manualFiles.addEventListener("input", updateActions);
// The page may have been open since before a new release was published, and
// each deploy replaces the previous release's files: read the manifest again
// right before downloading, so the files always match what the site serves.
async function currentRelease() {
  const shown = state.release?.available ? state.release.version : null;
  await loadManifest();
  if (!state.release?.available) throw new Error("o site não tem uma release disponível agora");
  if (shown && shown !== state.release.version) {
    log(`A página mostrava a v${shown}; o site já publicou a v${state.release.version}, que será gravada.`);
  }
  return state.release;
}

async function flashPackage(files, label) {
  const eraseAll = elements.releaseErase.checked;
  log(`${label}${eraseAll ? ", com a flash apagada antes" : ""}.`);
  const images = await Promise.all(files.map(firmwareFileFromUrl));
  await flash(images, eraseAll);
}

elements.flashRelease.addEventListener("click", async () => {
  try {
    const release = await currentRelease();
    await flashPackage(release.files, `Gravando T-Embed AI v${release.version}`);
  } catch (error) {
    log(`Imagem oficial não gravada: ${error.message || error}`);
  }
});
elements.flashDiagnostic.addEventListener("click", async () => {
  try {
    const release = await currentRelease();
    if (!release.diagnosticAvailable) throw new Error("esta release não tem o teste de tela");
    await flashPackage(release.diagnostic.files, `Gravando o teste de tela da v${release.version}`);
    log("Teste de tela: a tela deve alternar vermelho, verde, azul e branco, e os LEDs acompanham.");
  } catch (error) {
    log(`Teste de tela não gravado: ${error.message || error}`);
  }
});
// The Wi-Fi test reads the networks the T-Embed AI image saved in NVS, so
// it is never flashed with the flash erased, whatever the checkbox says.
elements.flashWifiTest.addEventListener("click", async () => {
  try {
    const release = await currentRelease();
    if (!release.wifiTestAvailable) throw new Error("esta release não tem o teste de Wi-Fi");
    log(`Gravando o teste de Wi-Fi da v${release.version} (a flash não é apagada: as redes salvas ficam).`);
    const images = await Promise.all(release.wifiTest.files.map(firmwareFileFromUrl));
    await flash(images, false);
    log("Teste de Wi-Fi gravado: ele começa sozinho e leva de 30 s a 2 min. Clique em Desconectar e depois em \"Ver resultado do teste de Wi-Fi\".");
  } catch (error) {
    log(`Teste de Wi-Fi não gravado: ${error.message || error}`);
  }
});
elements.flashManual.addEventListener("click", async () => {
  try {
    const files = await Promise.all(getManualFiles().map(async (item) => ({
      data: new Uint8Array(await item.file.arrayBuffer()), address: item.address, label: item.file.name,
    })));
    await flash(files, elements.eraseAll.checked);
  } catch (error) {
    log(`Arquivos locais não gravados: ${error.message || error}`);
  }
});

// ---------------------------------------------------------------------------
// Firmware console (Wi-Fi and AI key provisioning).  Talks to the running T-Embed AI
// image over USB CDC at 115200 baud; see src/services/SerialConsole.cpp.

function quoteArgument(value) {
  return `"${String(value).replace(/\\/g, "\\\\").replace(/"/g, '\\"')}"`;
}

async function withFirmwareConsole(task) {
  if (!navigator.serial) {
    elements.browserNotice.hidden = false;
    return;
  }
  if (state.busy) return;
  if (state.connected) {
    log("Fechando a conexão de gravação para falar com o firmware…");
    await disconnect();
  }
  elements.wifiButtons.forEach((button) => { button.disabled = true; });
  let port;
  let reader;
  try {
    log("Escolha a porta da T-Embed AI (o firmware precisa estar rodando).");
    port = await navigator.serial.requestPort();
    await port.open({ baudRate: 115200 });
    const encoder = new TextEncoder();
    const decoder = new TextDecoder();
    const writer = port.writable.getWriter();
    reader = port.readable.getReader();
    let buffer = "";
    const lines = [];

    const pump = (async () => {
      try {
        for (;;) {
          const { value, done } = await reader.read();
          if (done) break;
          buffer += decoder.decode(value, { stream: true });
          let index;
          while ((index = buffer.indexOf("\n")) >= 0) {
            const line = buffer.slice(0, index).replace(/\r$/, "");
            buffer = buffer.slice(index + 1);
            lines.push(line);
          }
        }
      } catch { /* reader cancelled */ }
    })();

    const send = async (command) => {
      lines.length = 0;
      await writer.write(encoder.encode(`${command}\n`));
    };
    // Waits until a line matches `done` (or the timeout), logging every line.
    const collect = async (done, timeoutMs) => {
      const started = Date.now();
      let logged = 0;
      while (Date.now() - started < timeoutMs) {
        while (logged < lines.length) {
          const line = lines[logged++];
          log(`placa › ${line}`);
          if (done(line)) return true;
        }
        await new Promise((resolve) => setTimeout(resolve, 60));
      }
      while (logged < lines.length) log(`placa › ${lines[logged++]}`);
      return false;
    };

    // Let the firmware's boot messages drain, then start from a clean line.
    await new Promise((resolve) => setTimeout(resolve, 300));
    await writer.write(encoder.encode("\n"));
    await task({ send, collect, port });

    writer.releaseLock();
    await reader.cancel();
    await pump;
  } catch (error) {
    log(`Console da placa: ${error.message || error}`);
  } finally {
    try { reader?.releaseLock(); } catch { /* already released */ }
    try { await port?.close(); } catch { /* already closed */ }
    elements.wifiButtons.forEach((button) => { button.disabled = false; });
  }
}

const isFinalReply = (line) => /^(OK|ERR)\b/.test(line);

elements.wifiForm.addEventListener("submit", async (event) => {
  event.preventDefault();
  const ssid = elements.wifiSsid.value;
  const password = elements.wifiPassword.value;
  if (!ssid || ssid.length > 32) {
    log("Informe um SSID de 1 a 32 caracteres.");
    return;
  }
  if (password && (password.length < 8 || password.length > 64)) {
    log("A senha Wi-Fi deve ter de 8 a 64 caracteres, ou ficar vazia para rede aberta.");
    return;
  }
  log(`Enviando a rede ${quoteArgument(ssid)} para a placa…`);
  await withFirmwareConsole(async ({ send, collect }) => {
    await send(`wifi add ${quoteArgument(ssid)} ${quoteArgument(password)}`);
    const answered = await collect((line) => /^(OK rede|ERR)/.test(line), 4000);
    if (!answered) {
      log("A placa não respondeu. Confirme que a imagem T-Embed AI está rodando e tente de novo.");
      return;
    }
    // Watch the connection attempt: a scan (up to 20 s) and up to 4 tries
    // of the strongest access point (up to 25 s, plus time for DHCP).
    let failed = false;
    const finished = await collect((line) => {
      if (/Wi-Fi: falha ao conectar/.test(line)) failed = true;
      return /Wi-Fi: (conectado|falha ao conectar)/.test(line);
    }, 65000);
    if (failed || !finished) {
      log("Ainda não conectou. Diagnóstico da placa:");
      await showWifiDiagnostic(send, collect);
    }
  });
  elements.wifiPassword.value = "";
});

async function showWifiDiagnostic(send, collect) {
  await send("wifi diag");
  const answered = await collect(isFinalReply, 3000);
  if (!answered) {
    log("A placa não respondeu ao diagnóstico (firmware anterior à 1.0.0-rc.6?).");
    return;
  }
  await collect(() => false, 600);  // the report lines that follow
}

elements.wifiForm.querySelector("#wifiDiagButton").addEventListener("click", () =>
  withFirmwareConsole(async ({ send, collect }) => showWifiDiagnostic(send, collect)));

// Runs the Wi-Fi test image again and shows every line up to its summary.
elements.wifiForm.querySelector("#wifiTestResultButton").addEventListener("click", () =>
  withFirmwareConsole(async ({ send, collect }) => {
    log("Rodando o teste de Wi-Fi na placa (de 30 s a 2 min)…");
    await send("teste");
    const finished = await collect((line) => /TESTE DE WI-FI: FIM/.test(line), 180000);
    if (!finished) {
      log("O teste não respondeu. Confirme que o teste de Wi-Fi está gravado e rodando (a tela mostra \"Teste de Wi-Fi\").");
      return;
    }
    await collect((line) => /^Copie estas linhas/.test(line), 3000);
  }));

elements.wifiForm.querySelector("#wifiScanButton").addEventListener("click", () =>
  withFirmwareConsole(async ({ send, collect }) => {
    await send("wifi scan");
    await collect((line) => /rede\(s\) encontrada/.test(line), 20000);
    await collect(() => false, 400);  // the list lines that follow
  }));

document.querySelector("#bootLogButton").addEventListener("click", () =>
  withFirmwareConsole(async ({ collect, port }) => {
    log("Reiniciando a placa para capturar o log de inicialização…");
    // ESP32-S3 USB-Serial/JTAG: RTS pulses EN (reset) while DTR stays low, so
    // the chip boots the installed firmware, not the ROM downloader.
    await port.setSignals({ dataTerminalReady: false, requestToSend: true });
    await new Promise((resolve) => setTimeout(resolve, 120));
    await port.setSignals({ dataTerminalReady: false, requestToSend: false });
    const gotOutput = await collect((line) => /^Console:/.test(line), 10000);
    await collect(() => false, 800);
    if (!gotOutput) {
      log("Nenhum log completo chegou. Se a porta sumiu no reinício, clique de novo e escolha a porta outra vez.");
    }
  }));

elements.wifiForm.querySelector("#wifiStatusButton").addEventListener("click", () =>
  withFirmwareConsole(async ({ send, collect }) => {
    await send("status");
    await collect(isFinalReply, 3000);
    await collect(() => false, 400);
  }));

// AI keys: `ai key <provider> "<key>"`. The firmware validates the key
// format, stores it in NVS and never echoes it; the key is not logged here.
elements.aiForm.addEventListener("submit", async (event) => {
  event.preventDefault();
  const provider = elements.aiProvider.value;
  const key = elements.aiKey.value.trim();
  if (key.length < 20 || key.length > 220 || /\s/.test(key)) {
    log("A chave deve ter de 20 a 220 caracteres, sem espaços.");
    return;
  }
  log(`Enviando a chave ${provider === "claude" ? "da Anthropic" : "do Google"} para a placa…`);
  await withFirmwareConsole(async ({ send, collect }) => {
    await send(`ai key ${provider} ${quoteArgument(key)}`);
    if (!(await collect(isFinalReply, 4000))) {
      log("A placa não respondeu. Confirme que a imagem T-Embed AI 0.4.0 ou mais nova está rodando.");
    }
  });
  elements.aiKey.value = "";
});

elements.aiForm.querySelector("#aiProviderButton").addEventListener("click", () =>
  withFirmwareConsole(async ({ send, collect }) => {
    await send(`ai provider ${elements.aiProvider.value}`);
    await collect(isFinalReply, 3000);
  }));

elements.aiForm.querySelector("#aiStatusButton").addEventListener("click", () =>
  withFirmwareConsole(async ({ send, collect }) => {
    await send("ai status");
    await collect(isFinalReply, 3000);
    await collect(() => false, 400);
  }));

elements.connect.disabled = true;
if (!navigator.serial || !window.isSecureContext) {
  elements.browserNotice.hidden = false;
  log("Web Serial requer Chrome/Edge em HTTPS ou localhost.");
}

try {
  const module = await import(`https://unpkg.com/esptool-js@${ESPTOOL_JS}/bundle.js`);
  ESPLoader = module.ESPLoader;
  Transport = module.Transport;
  if (!ESPLoader || !Transport) throw new Error("bundle não exportou ESPLoader e Transport");
  log(`Biblioteca de gravação carregada (esptool-js ${ESPTOOL_JS}).`);
  if (navigator.serial && window.isSecureContext) elements.connect.disabled = false;
  await loadManifest();
} catch (error) {
  elements.browserNotice.hidden = false;
  elements.browserNotice.textContent = `Ferramenta de gravação indisponível. Não foi possível carregar esptool-js: ${String(error.message || error)}.`;
  elements.connect.disabled = true;
  log(`Falha ao carregar esptool-js: ${error.message || error}`);
}
