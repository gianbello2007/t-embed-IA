# Pacotes para o Web Flasher

Esta pasta é a única origem de imagens que o botão **Gravar imagem oficial** aceita. A página exige que cada arquivo tenha hash SHA-256 no manifesto antes de habilitar esse botão.

## Publicar uma release

1. Compile e valide fisicamente o firmware.
2. Execute o empacotador a partir da raiz do projeto. Passe o `boot_app0.bin` da instalação PlatformIO/Arduino-ESP32:

```powershell
node tools/package-webflasher.mjs --version 0.1.0 --boot-app0 "C:\caminho\para\boot_app0.bin"
```

3. O comando copia os binários para `webflasher/firmware/releases/0.1.0/` (o `+` de uma versão com build vira `-` no nome da pasta), calcula SHA-256 e substitui `manifest.json`. Ele precisa dos builds `t_embed_ai` e `display_test` (`pio run -e t_embed_ai -e display_test`) e gera também a imagem única `…-completo.bin` de cada um (gravar em 0x0).
4. Sirva o diretório `webflasher/` por HTTPS ou `localhost` e teste no Chrome/Edge com uma placa real.

Os artefatos esperados do PlatformIO são:

| Arquivo | Origem | Offset |
| --- | --- | ---: |
| `bootloader.bin` | `.pio/build/t_embed_ai/bootloader.bin` | `0x0000` |
| `partitions.bin` | `.pio/build/t_embed_ai/partitions.bin` | `0x8000` |
| `boot_app0.bin` | Framework Arduino-ESP32 | `0xe000` |
| `t-embed-ai-<versão>.bin` | `.pio/build/t_embed_ai/firmware.bin` | `0x10000` |
| `teste-de-tela-<versão>.bin` | `.pio/build/display_test/firmware.bin` (com os três primeiros) | `0x10000` |
| `t-embed-ai-<versão>-completo.bin` | os quatro arquivos da T-Embed AI unidos, lacunas em 0xFF | `0x0` |

Não altere os offsets. O Web Flasher grava os arquivos sem alterar o cabeçalho do bootloader (modo, frequência e tamanho em `keep`). Na página, "Instalação limpa" vem marcada e apaga toda a flash antes de gravar a imagem oficial ou o teste de tela; desmarque para preservar a NVS (Wi-Fi e chaves) numa atualização. Para os arquivos locais, a opção de apagar fica desmarcada por padrão.

## Uso local para desenvolvimento

Web Serial precisa de contexto seguro. Com Node.js instalado:

```powershell
npx --yes serve webflasher
```

Abra a URL `localhost` mostrada pelo comando em Chrome ou Edge. Não abra `index.html` diretamente como `file://`, porque o navegador poderá bloquear Web Serial e o carregamento do manifesto.
