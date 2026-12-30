import { createHash } from "node:crypto";
import { copyFile, mkdir, readFile, writeFile } from "node:fs/promises";
import { existsSync } from "node:fs";
import { resolve, join, dirname } from "node:path";
import { fileURLToPath } from "node:url";

// Packs a PlatformIO build for the Web Flasher (webflasher/firmware/):
//  * the T-Embed AI image as four files at their offsets (bootloader,
//    partition table, boot_app0, application), written without touching
//    their headers;
//  * the same image merged into one file for offset 0x0, the format other
//    flashers (ESP Web Tools, Espressif's online esptool, Bruce's flasher)
//    take;
//  * the display test image (env display_test), to tell a flashing problem
//    from a firmware problem;
//  * the Wi-Fi test image (env wifi_test): scans, joins and tests the
//    internet with the saved networks, outside the rest of the firmware.
// Every file gets a SHA-256 in manifest.json; the page refuses anything else.

function argument(name) {
  const index = process.argv.indexOf(name);
  return index === -1 ? undefined : process.argv[index + 1];
}

function help(message) {
  if (message) console.error(`Erro: ${message}\n`);
  console.error("Uso: node tools/package-webflasher.mjs --version <x.y.z> --boot-app0 <caminho>");
  process.exitCode = 1;
}

const sha256 = (data) => createHash("sha256").update(data).digest("hex");

// esptool merge_bin, raw format: every part at its offset, gaps filled with
// 0xFF (erased flash), the file ends where the last part ends.
function merge(parts) {
  const end = Math.max(...parts.map((part) => part.offset + part.data.length));
  const image = Buffer.alloc(end, 0xff);
  const sorted = [...parts].sort((a, b) => a.offset - b.offset);
  for (let i = 0; i < sorted.length; i += 1) {
    const part = sorted[i];
    const next = sorted[i + 1];
    if (next && part.offset + part.data.length > next.offset) {
      throw new Error(`${part.name} invade o offset de ${next.name}`);
    }
    part.data.copy(image, part.offset);
  }
  return image;
}

const version = argument("--version");
const bootApp0 = argument("--boot-app0");
if (!version || !/^[0-9]+\.[0-9]+\.[0-9]+(?:-[\w.-]+)?(?:\+[\w.-]+)?$/.test(version)) {
  help("informe uma versão semântica, por exemplo 0.1.0");
} else if (!bootApp0) {
  help("informe o caminho do boot_app0.bin");
} else {
  const root = resolve(dirname(fileURLToPath(import.meta.url)), "..");
  const build = join(root, ".pio", "build", "t_embed_ai");
  const testBuild = join(root, ".pio", "build", "display_test");
  const wifiBuild = join(root, ".pio", "build", "wifi_test");
  // "+" (build metadata) stays out of URLs and file names.
  const slug = version.replaceAll("+", "-");
  const releaseRelative = `releases/${slug}`;
  const releaseDirectory = join(root, "webflasher", "firmware", "releases", slug);

  const common = [
    { name: "bootloader.bin", source: join(build, "bootloader.bin"), output: "bootloader.bin", address: "0x0000" },
    { name: "partitions.bin", source: join(build, "partitions.bin"), output: "partitions.bin", address: "0x8000" },
    { name: "boot_app0.bin", source: resolve(bootApp0), output: "boot_app0.bin", address: "0xe000" },
  ];
  const firmware = [
    ...common,
    { name: `t-embed-ai-${slug}.bin`, source: join(build, "firmware.bin"), output: `t-embed-ai-${slug}.bin`, address: "0x10000" },
  ];
  const displayTest = [
    ...common,
    { name: `teste-de-tela-${slug}.bin`, source: join(testBuild, "firmware.bin"), output: `teste-de-tela-${slug}.bin`, address: "0x10000" },
  ];

  const wifiTest = [
    ...common,
    { name: `teste-de-wifi-${slug}.bin`, source: join(wifiBuild, "firmware.bin"), output: `teste-de-wifi-${slug}.bin`, address: "0x10000" },
  ];

  const absent = [...firmware, ...displayTest, ...wifiTest].filter((file) => !existsSync(file.source)).map((file) => file.source);
  if (absent.length > 0) {
    help(`artefatos ausentes:\n${[...new Set(absent)].map((file) => `- ${file}`).join("\n")}`);
  } else {
    await mkdir(releaseDirectory, { recursive: true });

    const pack = async (files) => {
      const entries = [];
      for (const file of files) {
        const destination = join(releaseDirectory, file.output);
        await copyFile(file.source, destination);
        const data = await readFile(destination);
        entries.push({ name: file.name, path: `${releaseRelative}/${file.output}`, address: file.address, sha256: sha256(data), size: data.length });
      }
      return entries;
    };
    const writeMerged = async (files, output) => {
      const parts = [];
      for (const file of files) {
        parts.push({ name: file.name, offset: Number.parseInt(file.address, 16), data: await readFile(file.source) });
      }
      const image = merge(parts);
      await writeFile(join(releaseDirectory, output), image);
      return { name: output, path: `${releaseRelative}/${output}`, address: "0x0", sha256: sha256(image), size: image.length };
    };

    const manifest = {
      schema: 2,
      board: "t_embed_ai",
      chip: "ESP32-S3",
      available: true,
      version,
      notes: `T-Embed AI ${version}. Compilada pelo GitHub Actions; ainda em validação na placa.`,
      files: await pack(firmware),
      merged: await writeMerged(firmware, `t-embed-ai-${slug}-completo.bin`),
      diagnostic: {
        name: "Teste de tela",
        notes: "Imagem mínima: liga a tela e alterna vermelho, verde, azul e branco (os LEDs acompanham). Serve para saber se o problema é a gravação ou o firmware.",
        files: await pack(displayTest),
        merged: await writeMerged(displayTest, `teste-de-tela-${slug}-completo.bin`),
      },
      wifiTest: {
        name: "Teste de Wi-Fi",
        notes: "Imagem só com o rádio, a tela e o console: compara a busca do núcleo com a da rc.7, tenta três formas de conexão com a rede salva e testa DNS, HTTP e HTTPS. Mantém as redes salvas.",
        files: await pack(wifiTest),
        merged: await writeMerged(wifiTest, `teste-de-wifi-${slug}-completo.bin`),
      },
    };
    await writeFile(join(root, "webflasher", "firmware", "manifest.json"), `${JSON.stringify(manifest, null, 2)}\n`);
    // The USB file receiver is offered for download on the same page.
    await mkdir(join(root, "webflasher", "tools"), { recursive: true });
    await copyFile(join(root, "tools", "tembed_receiver.py"), join(root, "webflasher", "tools", "tembed_receiver.py"));
    console.log(`Release v${version} publicada em webflasher/firmware/${releaseRelative}.`);
  }
}
