# T-Embed AI

Firmware modular para transformar a LILYGO T-Embed CC1101 Plus em um assistente de produtividade portátil. A inteligência artificial é sempre remota: este firmware nunca tenta executar um modelo de linguagem no ESP32-S3.

A imagem atual (Fase 3, v0.4.0) traz chat com **Claude** e **Gemini** por API, com respostas em streaming, Markdown e matemática na tela, anexos do MicroSD, ditado por voz e histórico salvo. Por baixo estão a interface da Fase 2 (apps, transições animadas, fontes suaves, teclado virtual) e a base da Fase 1 (display, encoder, MicroSD, bateria, Wi-Fi e console USB). Recursos não implementados não aparecem como funcionais.

## Estado atual

| Área | Estado |
| --- | --- |
| Plataforma específica T-Embed | Baseada no mapa de pinos oficial, pendente de confirmação da revisão física |
| Display ST7789 em 320 x 170 | Implementado na fundação |
| Encoder e botão de usuário | Implementado por eventos, com clique e pressionamento longo |
| LEDs WS2812 | Serviço centralizado de estado implementado |
| MicroSD e diretórios | Implementado; informa ausência ou erro de montagem |
| Descoberta PN532 / BQ27220 / BQ25896 | Implementada por I2C; não altera o carregador |
| Bateria (BQ27220 + status do BQ25896) | Telemetria somente leitura; tela própria |
| Wi-Fi | Redes salvas na NVS, busca, reconexão automática; configuração na própria placa, pelo Web Flasher ou console USB |
| Interface (Fase 2) | AppManager, Início com relógio e carrossel, teclado virtual, Configurações, Sistema |
| Relógio | NTP com fuso configurável |
| Chat com IA (Fase 3) | Claude e Gemini em streaming, Markdown e TeX, anexos, histórico JSONL no MicroSD, troca de provedor e modelo |
| Voz | Ditado pelo microfone PDM com transcrição pelo Gemini |
| Chaves de API | NVS (não criptografada), configuráveis na placa, no console USB ou no Web Flasher |
| Arquivos, editor, terminal, USB HID | Ainda não implementados |
| CC1101 / nRF24 / IR | Não inicializados nesta etapa; nenhuma transmissão é feita |

## Compilar

Instale PlatformIO Core e execute:

```powershell
pio run -e t_embed_ai
pio run -e t_embed_ai -t upload
pio device monitor -b 115200
```

Leia [docs/BUILD.md](docs/BUILD.md) antes da primeira gravação e [docs/HARDWARE_AUDIT.md](docs/HARDWARE_AUDIT.md) antes de conectar um nRF24L01 ou testar rádios.

## Instalação rápida

Após o workflow **Build firmware and publish Web Flasher** concluir com sucesso, abra o [Web Flasher](https://gianbello2007.github.io/t-embed-IA/) no Chrome ou Edge, conecte a placa por USB-C e clique em **Gravar imagem oficial**. O pacote publicado contém os binários e hashes gerados pelo próprio build; nenhuma imagem é disponibilizada manualmente sem uma compilação aprovada.

## Configurar o Wi-Fi

Com a imagem gravada e a placa ligada, abra o painel **Configurar Wi-Fi** do Web Flasher, informe a rede e a senha e clique em **Enviar para a placa**. Também é possível usar qualquer monitor serial a 115200 baud:

```text
wifi add "Minha Rede" "minha senha"
wifi scan
status
```

## Configurar a IA

Você precisa de uma chave de API própria: da Anthropic para o Claude e/ou do Google para o Gemini. A chave do Google também é usada na transcrição de voz. Formas de enviar a chave:

- **Na placa**: Configurações → Inteligência artificial → Chave da Anthropic ou Chave do Google.
- **Web Flasher**: painel **Configurar IA**.
- **Console USB** (115200 baud):

```text
ai key claude "sua-chave-da-anthropic"
ai key gemini "sua-chave-do-google"
ai provider claude
ai status
```

A chave nunca é exibida de volta. Ela fica na NVS, que não é criptografada: use chaves com limite de gasto e revogue-as se perder a placa. Detalhes em [docs/API_INTEGRATION.md](docs/API_INTEGRATION.md).

## Navegação

| Controle | Ação |
| --- | --- |
| Girar o encoder | mover a seleção / rolar |
| Clicar o encoder | abrir / confirmar |
| Segurar o encoder | ação secundária (no teclado: próxima categoria) |
| Clicar o botão de usuário | voltar (no teclado: apagar) |
| Segurar o botão de usuário | voltar ao Início (no teclado: cancelar) |

Para conectar ao Wi-Fi na própria placa: Configurações → Wi-Fi → Buscar redes → escolha a rede → digite a senha no teclado → OK.

No Chat, clique em uma conversa para abri-la (segure para apagar). Dentro dela: gire para rolar, clique para escrever e segure para abrir o menu (ditar, anexar, trocar provedor ou modelo, nova conversa). O botão de usuário cancela uma resposta em andamento.

## Documentação

- [Auditoria de hardware](docs/HARDWARE_AUDIT.md)
- [Arquitetura](docs/ARCHITECTURE.md)
- [Integração da IA](docs/API_INTEGRATION.md)
- [Compilação e gravação](docs/BUILD.md)
- [Plano de validação](docs/VALIDATION.md)
- [Fontes e licenças](docs/FONTS.md)
- [Web Flasher](webflasher/README.md)
- [Registro de mudanças](CHANGELOG.md)

## Licença

MIT. Consulte [LICENSE](LICENSE).
