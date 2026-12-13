# T-Embed AI

Firmware modular para transformar a LILYGO T-Embed CC1101 Plus em um assistente de produtividade portátil. A inteligência artificial é sempre remota: este firmware nunca tenta executar um modelo de linguagem no ESP32-S3.

A imagem atual (Fase 8, v0.9.0) traz chat com **Claude** e **Gemini** por API (respostas em streaming, Markdown e matemática na tela, anexos do MicroSD, ditado por voz e histórico salvo), um **terminal com IA** (comandos próprios do firmware e blocos de código que viram arquivos no MicroSD), um **gerenciador de arquivos**, um **editor de texto e código** com destaque de sintaxe e alterações propostas pela IA, revisadas linha a linha antes de aplicar, e o **USB**: a placa digita textos e códigos no computador como um teclado (ABNT2, US e US internacional, sempre com prévia e confirmação) e envia arquivos do MicroSD para um programa receptor em Python, **scripts Python e JavaScript** executados no próprio aparelho (MicroPython e QuickJS, com confirmação antes de rodar, permissões por pasta, tempo e memória limitados e botão de parar) e o **Hardware Lab**, um banco de testes de cada parte da placa (display, encoder, LEDs, microfone, alto-falante, NFC, CC1101, nRF24, infravermelho, bateria e MicroSD) que nunca transmite por rádio. Por baixo estão a interface da Fase 2 (apps, transições animadas, fontes suaves, teclado virtual) e a base da Fase 1 (display, encoder, MicroSD, bateria, Wi-Fi e console USB). Recursos não implementados não aparecem como funcionais.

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
| Arquivos (Fase 4) | Navegar, copiar, mover, renomear, apagar, buscar e enviar ao chat, com progresso e cancelamento |
| Editor (Fase 4) | Arquivos até 8 MB, destaque de sintaxe, desfazer, buscar e substituir, salvamento atômico, alteração pela IA com revisão das diferenças |
| Terminal (Fase 5) | 53 comandos (sistema, rede, arquivos, apps, IA, código, scripts, USB), modo IA, blocos de código para ver, salvar, editar, executar, copiar, alterar e digitar no computador |
| USB (Fase 6) | Teclado HID com 3 layouts, prévia, contagem, pausa, velocidade e atalhos; envio de arquivos por CDC com protocolo próprio e receptor Python (`tools/tembed_receiver.py`) |
| Scripts (Fase 7) | Python (MicroPython 1.29) e JavaScript (QuickJS-ng 0.18) no aparelho: app Scripts, Executar em Arquivos, Editor, Terminal e blocos de código; confirmação, sandbox por pasta, LEDs com permissão, limites de tempo e memória, parada não capturável. C++ só como código-fonte. Detalhes em [docs/SCRIPTS.md](docs/SCRIPTS.md) |
| Hardware Lab (Fase 8) | Testes de display (cores, pixels, orientação, brilho, FPS), encoder e botões, LEDs, microfone (níveis, ruído, WAV), alto-falante (tons, varredura, gravação), NFC (UID e tipo de cartão), CC1101 (identificação e nível de RF, só recepção), nRF24 opcional (sonda com CE desligado), IR (decodifica NEC/Samsung/Sony e reenvia um código seu com confirmação), bateria (BQ27220 e BQ25896, só leitura) e MicroSD (velocidade com verificação). Detalhes em [docs/HARDWARE_LAB.md](docs/HARDWARE_LAB.md) |

## Compilar

Instale PlatformIO Core, baixe os motores de script (uma vez; precisa de git, make, gcc e Python 3 no Linux, macOS ou WSL) e execute:

```powershell
bash tools/runtimes/fetch.sh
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

No Chat, clique em uma conversa para abri-la (segure para apagar). Dentro dela: gire para rolar, clique para escrever e segure para abrir o menu (ditar, anexar, trocar provedor ou modelo, renomear, nova conversa). O botão de usuário cancela uma resposta em andamento.

Em Arquivos, clique em uma pasta para entrar e em `..` (ou no botão de usuário) para subir. Clique em um arquivo, ou segure sobre qualquer item, para abrir a folha de ações: abrir no editor, enviar ao chat, renomear, copiar, recortar, duplicar, apagar e propriedades, seguidas das ações da pasta atual (colar, nova pasta, novo arquivo, buscar, ir para, ordenar, espaço do cartão). As pastas do sistema ficam protegidas.

No Terminal, clique para digitar um comando e segure para o menu (comandos rápidos, recentes, blocos de código, modo IA). `help` lista os comandos e `help <comando>` explica um deles. Exemplos:

```text
ai crie um script python que lista os arquivos de uma pasta
save 1                 # pergunta nome e pasta; o padrão é SCRIPTS/PYTHON
edit 1                 # salva e abre no editor
fix ~/SCRIPTS/PYTHON/lista.py faltou tratar pasta vazia
cd ~/DOCUMENTS
ls
organize               # a IA sugere como organizar a pasta atual
```

O terminal é um interpretador próprio do firmware, não um shell do computador: a IA não executa código nem acessa o MicroSD; ela só vê o que você envia.

No **USB**, "Ativar modo USB" liga o teclado e a porta de dados até reiniciar (o console serial e o Web Flasher param de responder nesse tempo; "Voltar ao modo console" reinicia a placa no modo normal). Escolha o layout igual ao do computador. "Digitar texto…", "Digitar arquivo…" e "Digitar no computador" (Arquivos, Editor e visualizador de código) abrem a prévia: confira o texto e os avisos, clique para abrir as opções e escolha **Digitar agora**; você tem 3 s para clicar na janela do computador. Durante a digitação, clique para pausar, gire para mudar a velocidade e use o botão para cancelar. Nenhum Enter final é enviado.

Para receber arquivos no computador, rode o receptor (`pip install pyserial`, depois `python tembed_receiver.py --pasta Recebidos`) e, na placa, use "Enviar arquivo ao computador…" ou Arquivos → Enviar ao computador. Sem o receptor aberto, nada é gravado no computador. Detalhes, protocolo e limitações em [docs/USB.md](docs/USB.md).

No Editor, gire para mover a linha atual, clique para editá-la no teclado e segure para abrir o menu (linhas, desfazer, buscar, substituir, salvar, pedir alteração à IA, analisar no chat). A proposta da IA aparece como diferenças: gire para rolar e clique para escolher entre aplicar, salvar como novo arquivo, pedir outra alteração ou descartar.

## Documentação

- [Auditoria de hardware](docs/HARDWARE_AUDIT.md)
- [Arquitetura](docs/ARCHITECTURE.md)
- [Integração da IA](docs/API_INTEGRATION.md)
- [USB: teclado e envio de arquivos](docs/USB.md)
- [Compilação e gravação](docs/BUILD.md)
- [Plano de validação](docs/VALIDATION.md)
- [Fontes e licenças](docs/FONTS.md)
- [Web Flasher](webflasher/README.md)
- [Registro de mudanças](CHANGELOG.md)

## Licença

MIT. Consulte [LICENSE](LICENSE).
