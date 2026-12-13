# Arquitetura

## Princípios

- A IA está fora do dispositivo. O ESP32 coleta entrada, mantém o histórico local, faz a requisição e apresenta a resposta.
- Aplicações nunca acessam GPIO ou SPI diretamente. Elas recebem serviços do núcleo.
- Estado real e indisponibilidade explícita são preferidos a telas simuladas.
- Operações de rede, SD, áudio e rádio devem rodar fora da tarefa de UI, sincronizadas por filas e mutexes.

## Estrutura atual

```text
src/
  core/       System (boot e laço principal), AppManager (pilha de apps, transições, barra de status, toasts)
  hardware/   placa, SPI, display, entrada (encoder por interrupção), LEDs, MicroSD, bateria, sondagem I2C, microfone PDM, alto-falante I2S, IR, PN532, CC1101 (só recepção), nRF24 (sonda), teste do MicroSD
  lab/        lógica do Hardware Lab sem hardware: IrCodec, Pn532Protocol, RadioMath, PowerStatus, AudioTools (tons e medidor de nível), SdPattern
  services/   Wi-Fi, console USB, configurações (NVS), relógio (NTP), FileOps (operações no MicroSD, diário, jobs em fatias)
  net/        HttpsClient (TLS com pacote de CAs embutido, corpo em streaming, SSE/chunked)
  ai/         AiConfig (preferências e chaves na NVS), AiService (tarefa de rede), ClaudeProvider, GeminiProvider, histórico JSONL, CodeBlocks (blocos de código das respostas)
  terminal/   CommandLine (separação de argumentos, resolução de caminhos)
  usb/        KeyLayout (texto → teclas HID por layout), TransferProtocol (quadros, CRC, envio stop-and-wait), UsbService (troca de PHY, tarefas de digitação e de envio)
  script/     ScriptApi (interface C dos motores), PythonEngine (MicroPython), JsEngine (QuickJS-ng), ScriptSandbox (caminhos permitidos), ScriptRunner (tarefa do script e host)
  editor/     TextBuffer (documento por linhas sobre o MicroSD), Syntax (destaque), LineDiff (diferenças linha a linha)
  ui/         tema, Gfx (fontes suaves, ícones, componentes, animações), ListView, teclado virtual, RichText (Markdown e TeX), FilePicker, Sheet (folha de ações e cartão de progresso)
  apps/       Início, Chat, Terminal (+ TerminalCommands), Ditado, IA (configurações), Arquivos, Editor, CodeViewer, CodeActions, Scripts (+ ScriptRunApp), USB (+ HidTypeApp, CdcSendApp), Hardware Lab (apps/lab: 11 telas de teste), Sistema, Configurações
  main.cpp    ponto de entrada Arduino mínimo
include/      contratos públicos dos módulos
data/cert/    pacote de autoridades raiz embutido no firmware
lib/          configuração dos motores de script (library.json, mpconfigport.h); as fontes vêm de tools/runtimes/fetch.sh
tools/        geração de fontes, geração do pacote de CAs, checagem estrutural, o receptor USB (tembed_receiver.py) e runtimes/fetch.sh (MicroPython e QuickJS-ng fixados)
tests/host/   testes de lógica compilados para o computador (AddressSanitizer e UBSan), executados no CI
```

## Boot

```text
boot
  -> Settings: carrega brilho, cores, encoder, fuso, LEDs e tempo de tela da NVS (tembed-cfg)
  -> Board: CS SPI inativos, I2C, domínio GPIO15 ligado
  -> Input: encoder decodificado em interrupção (tabela de quadratura), botões com clique e toque longo
  -> RGB + Display ST7789 (HSPI) + backlight AW9364 + opções do painel (inversão, ordem RGB/BGR)
  -> MicroSD no mesmo SPIClass do display + diretórios /T-EMBED-AI
  -> FileOps::recover: conclui uma troca de arquivo interrompida (diário), recupera conversas .tmp, limpa TEMP
  -> I2C passivo (PN532 / BQ27220 / BQ25896) e Battery somente leitura
  -> WiFiService (redes da NVS), TimeService (NTP quando houver rede)
  -> AiConfig (tembed-ai e tembed-keys), ConversationStore, AiService (cria a tarefa de IA no núcleo 0)
  -> SerialConsole
  -> UsbService: só carrega as preferências do teclado (tembed-usb); o USB continua no modo console
  -> Gfx: sprite de quadro 320 x 170 na PSRAM + sprite de captura para transições
  -> AppManager com o app Início na base da pilha
```

## Laço principal

```text
System::tick (sem bloqueio):
  Input::poll -> AppManager::handle (app do topo; clique não tratado do botão de usuário volta)
  WiFiService / Battery / SerialConsole / TimeService / Rgb::tick
  ChatApp::service e TerminalApp::service (guardam a resposta da IA que terminou e avançam jobs de arquivo, mesmo com outro app na tela)
  AppManager::tick -> desenha somente quando o app pede (16 ms em animação, 1 s parado)
```

### AppManager

- Pilha de até 8 apps. `push`/`pop`/`home` com transição deslizante de 220 ms entre um instantâneo do quadro anterior e o novo.
- Botão de usuário: clique volta um nível (se o app não consumir o evento); toque longo volta ao Início.
- Barra de status de 18 px: título do app à esquerda; relógio, MicroSD, sinal do Wi-Fi e bateria à direita.
- Toasts com animação, escurecimento da tela após o tempo configurado (o primeiro toque só acorda a tela).
- Os apps recebem um `Services` com ponteiros para display, entrada, LEDs, armazenamento, Wi-Fi, bateria, configurações, relógio, IA, histórico e microfone; nenhum app toca GPIO ou SPI diretamente.

### IA

- `AiService` é a única tarefa extra (núcleo 0, 16 KB de pilha, prioridade 2). Recebe um pedido por vez (chat, transcrição ou lista de modelos), publica o estado em uma variável atômica e acumula o texto recebido sob mutex. A UI nunca espera a rede: ela lê o texto parcial a cada quadro.
- `HttpsClient` escreve o corpo em duas passagens (contagem e envio) e lê anexos do MicroSD em blocos, sempre com o `SpiBus` travado, porque o MicroSD divide o barramento com o display.
- Detalhes de endpoints, modelos e chaves em [API_INTEGRATION.md](API_INTEGRATION.md).

### Arquivos e escrita segura

- `FileOps` é a única porta dos apps para o MicroSD. Cada método público trava o `SpiBus` (o mutex não é recursivo, então os métodos nunca se chamam travados).
- Substituir um arquivo (`commitReplace`): o conteúdo novo é escrito em `<arquivo>.tmp`; um diário em `/T-EMBED-AI/CONFIG/commit.journal` registra origem e destino; o destino é apagado, o `.tmp` renomeado e o diário removido. No boot, `recover()` termina qualquer troca registrada no diário.
- `FileJob` executa cópia, movimento, exclusão, medição e busca em duas etapas: planejamento (percorre a árvore com uma pilha, até 5000 itens, e confere o espaço livre na cópia) e execução (blocos de 8 KB; exclusão de trás para frente). O app chama `step()` com orçamento de 25 ms por quadro, desenha o progresso e pode cancelar entre passos. Mover dentro do cartão é um `rename` instantâneo.
- `/T-EMBED-AI` e suas pastas de primeiro nível são protegidas: não podem ser renomeadas, movidas nem apagadas.

### Editor

- `TextBuffer` guarda cada linha como referência (deslocamento e tamanho) no arquivo original ou como texto editado na PSRAM. A leitura passa por um cache LRU de 6 blocos de 4 KB, então um arquivo de 8 MB abre sem ser carregado inteiro. A indexação roda em fatias (detecta BOM, CRLF/LF, terminações misturadas e binário).
- Edições são operações de substituição de intervalos de linhas, agrupáveis, com 64 passos de desfazer. Salvar escreve no `.tmp`, troca pelo diário e reancora as linhas no arquivo novo.
- `Syntax` colore uma linha por vez (até 2048 bytes) para 7 linguagens; `LineDiff` usa o algoritmo de Myers com hash de linhas e, acima de 800 edições, recai em uma troca do bloco do meio.
- A alteração pela IA usa o mesmo `AiService` do chat, com prompt de sistema próprio, e nunca grava sozinha: a proposta vira uma revisão de diferenças e só entra no buffer quando o usuário escolhe "Aplicar".

### Terminal

- `TerminalApp` mantém uma lista de entradas (comando, saída, erro, sucesso, nota, bloco, resposta da IA). Saídas são quebradas em linhas na fonte mono; respostas da IA usam o `RichText`. Até 160 entradas.
- Os comandos ficam numa tabela (`TerminalCommands.cpp`) com nome, módulo, uso, ajuda e método. Acrescentar um comando é uma linha na tabela e um método. `help` é gerado da tabela.
- `CommandLine` separa argumentos (aspas simples e duplas, `\"`), devolve o resto da linha para textos livres (`ai …`, `change 1 …`) e resolve caminhos (`~`, `.`, `..`). É testado no computador.
- A sessão de IA do terminal é uma `Conversation` com prompt de sistema próprio, salva no `ConversationStore`. `CodeBlocks` extrai os blocos de cada resposta; eles recebem números que valem para a sessão inteira.
- `CodeActions` (salvar com nome e pasta, abrir no editor, copiar) e `CodeViewer` são compartilhados entre terminal e chat. Nada é sobrescrito: `FileOps::uniqueName` escolhe " (2)".
- Operações longas (`cp`, `rm -r`, `du`, `find`) usam o mesmo `FileJob` do gerenciador de arquivos, avançado por `service()`.

### USB

- O boot é sempre no modo console (`ARDUINO_USB_MODE=1`: USB Serial/JTAG, Web Flasher e console). `UsbService::activate()` cria o teclado (`USBHIDKeyboard`) e a porta de dados (`USBCDC`) só nessa hora, porque os construtores registram as interfaces no TinyUSB, e então chama `USB.begin()`, que passa o PHY para o USB-OTG até reiniciar. Antes disso o console deixa de esperar pela porta (`setTxTimeoutMs(0)`). `restartToConsole()` reseta o USB-OTG, devolve os pinos ao USB Serial/JTAG e reinicia.
- `KeyLayout` converte UTF-8 em toques (modificadores + tecla) para ABNT2, US e US internacional: tabelas de ASCII, teclas mortas para acentos, AltGr, tipografia para ASCII e contagem dos caracteres sem tecla. É lógica pura, testada no computador.
- A digitação roda na tarefa `usb-type` (núcleo 1, prioridade 3), acordada por notificação só quando o usuário confirma na `HidTypeApp`. Ela lê a velocidade a cada tecla, pausa sem cabo ou com o computador em repouso, para quando a tela é fechada e sempre envia um relatório vazio no fim.
- O envio roda na tarefa `usb-xfer` (núcleo 1, prioridade 2), que responde ao receptor mesmo sem envio em andamento e executa o `xfer::Sender` (stop-and-wait, reenvio por tempo ou NAK, CRC por bloco e do arquivo). A UI pede envio e cancelamento por variáveis e lê o estado copiado sob `portMUX`; a tarefa nunca espera a UI. A leitura do arquivo trava o `SpiBus` a cada bloco de 4 KB.
- O protocolo e o receptor estão em [USB.md](USB.md). O mesmo `TransferProtocol.cpp` do firmware é testado no CI contra o receptor Python real (`tests/host/cdc_sim.cpp` + `test_transfer.py`).

### Scripts

- Dois motores reais, compilados como bibliotecas: MicroPython 1.29.0 (porta embed) e QuickJS-ng 0.18.0. A escolha e a comparação estão em [SCRIPTS.md](SCRIPTS.md). Não há interpretador nem compilador de C++.
- Os motores são C puro e só falam com a placa por `script_host_t` (`include/script/ScriptApi.h`): memória, console, entrada, parada, tempo, arquivos e LEDs. Os mesmos arquivos rodam no computador nos testes (`tests/host/test_scripts.cpp`).
- `ScriptRunner` executa um script por vez na tarefa `script` (núcleo 0, prioridade 1, pilha de 32 KB na RAM interna). A memória do interpretador vem da PSRAM. A UI lê a saída em pedaços sob mutex (com freio a partir de 32 KB pendentes), responde `input()` por semáforo e pede a parada por variável; a tarefa cede a CPU a cada 30 ms.
- Parar e tempo máximo: o MicroPython consulta o host a cada 64 saltos (`MICROPY_VM_HOOK_*`) e aborta a VM com `mp_sched_vm_abort`; o QuickJS usa o *interrupt handler*. Nos dois casos o erro não pode ser capturado pelo script.
- `ScriptSandbox` resolve cada caminho: só a pasta do script e as subpastas (pastas do sistema e a raiz caem na pasta da linguagem), nomes válidos para FAT, leitura e gravação conforme a permissão. Os arquivos passam por `FileOps` (trava do `SpiBus`). Os LEDs ficam com o script só com permissão; o `Rgb` mostra as cores no laço da UI e restaura o estado no fim.
- `ScriptRunApp` é a tela de confirmação, o console e o resultado; `ScriptsApp` reúne exemplos, novos scripts e permissões padrão (NVS `tembed-script`). Arquivos, Editor, Terminal e o visualizador de código abrem a mesma tela.

### Hardware Lab

- Menu com 11 seções (`apps/lab/`), cada uma uma tela empilhada. O que liga um periférico liga em `onEnter()` e desliga em `onExit()`: microfone, alto-falante (driver I2S instalado só enquanto toca), campo do PN532, receptor do CC1101 (SPWD ao sair), receptor IR (interrupção removida).
- Tudo roda na tarefa da UI sem bloquear: o PN532 é uma máquina de estados que envia o comando e lê ACK e resposta em quadros seguintes; o alto-falante é alimentado com escritas I2S não bloqueantes; o teste do MicroSD faz um bloco de 8 KB por quadro com a trava do `SpiBus` só durante o bloco; o CC1101 e o nRF24 seguram a trava por poucos milissegundos (tempo de 200 ms para conseguir a trava).
- IR sem RMT (o FastLED usa o RMT): recepção por interrupção de borda com `micros()`, transmissão por portadora LEDC; cada envio bloqueia só o tempo do quadro (cerca de 70 ms; 3 × 45 ms no Sony).
- Sem caminho de transmissão de rádio no código, conferido por `tools/check-project.mjs`. Regras e seções em [HARDWARE_LAB.md](HARDWARE_LAB.md).
- `App::ownsBacklight()` deixa a tela de brilho controlar o backlight sem o escurecimento automático nem o "acordar" do AppManager.

### Texto rico

`RichText` diagrama a resposta em linhas: títulos, listas, citações, regras, blocos de código com fundo, tabelas em fonte mono, **negrito**, `código` e matemática (`$…$`, `\(…\)`, `$$…$$`), que é convertida de TeX para Unicode (frações, índices, raízes, letras gregas, ℝ, ∑, ∫…). Caracteres que as fontes não têm são trocados por equivalentes ou descartados, nunca viram quadrados.

### Teclado virtual

App empilhável que devolve o texto por callback. Categorias `abc`, `àé`, `123`, `</>`, `∑` e `TeX`, com Shift; linha de funções (⇧, espaço, ⌫, ←, →, ↵, OK). Encoder gira com aceleração, clique digita, toque longo troca de categoria; botão de usuário apaga e, com toque longo, cancela. Modo senha mostra apenas pontos.

## Concorrência

| Tarefa | Núcleo sugerido | Comunicação | Requisito |
| --- | ---: | --- | --- |
| UI (AppManager) | 1 | fila de UI | nunca bloquear em rede, SD ou áudio |
| eventos de entrada | 1 | `Queue<InputEvent>` | debounce e repetição contextual |
| rede/IA (`AiService`, implementada) | 0 | estado atômico + texto sob mutex | HTTPS, timeouts e cancelamento |
| armazenamento (`FileJob`, implementado) | 1 (fatias de 25 ms) | `SpiBus` | leitura por streaming, escrita atômica, cancelável |
| captura/reprodução de áudio (implementada na UI) | 1 | DMA do I2S lido/escrito sem bloquear a cada quadro | microfone no I2S0, alto-falante no I2S1, drivers instalados só durante o uso |
| digitação USB (`usb-type`, implementada) | 1 | notificação + variáveis atômicas | só depois de "Digitar agora"; cancela ao sair da tela |
| envio USB (`usb-xfer`, implementada) | 1 | pedido/estado sob `portMUX` + `SpiBus` | responde ao receptor; nunca grava sem ele |
| script (`script`, implementada) | 0 | saída sob mutex, `input()` por semáforo, parada por variável | só depois de "Executar agora"; para ao sair da tela |

As demais tarefas só serão criadas quando uma fase precisar delas e depois da medição de uso de RAM na placa.

## Dados persistentes

- MicroSD: conversas JSONL, documentos, projetos, scripts, cache, logs, temporários e backups dentro de `/T-EMBED-AI`. Recentes do editor em `/T-EMBED-AI/CONFIG/recent.txt`; diário de troca em `/T-EMBED-AI/CONFIG/commit.journal`.
- NVS: redes Wi-Fi conhecidas (namespace `tembed-wifi`, até 5), configurações da interface (`tembed-cfg`), preferências de IA (`tembed-ai`), chaves de API (`tembed-keys`), preferências do teclado USB (`tembed-usb`: layout, velocidade, quebra de linha, tabulação, recuo) e permissões padrão dos scripts (`tembed-script`: arquivos, LEDs, tempo máximo, memória). A NVS não é criptografada: acesso físico à flash permite extrair senhas e chaves. Ativar criptografia de flash exige queimar eFuses (irreversível) e por isso não é feito pelo firmware; a decisão fica para a fase de refinamento, com o usuário.
- Flash interna: apenas NVS e armazenamento técnico do firmware; não contém chats nem chaves em texto simples.

## Renderização

A interface usa TFT_eSPI diretamente, sem LVGL: cada quadro é desenhado em um sprite de 16 bits na PSRAM e enviado inteiro ao display (cerca de 22 ms a 40 MHz), o que elimina cintilação e permite transições. As fontes suaves são descritas em [FONTS.md](FONTS.md).

## Próximo marco

Fase 9: Refinamento (memória, consumo, tratamento de falhas, estabilidade, desempenho gráfico, documentação e plano de teste na placa).
