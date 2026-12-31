# Arquitetura

## Princípios

- A IA está fora do dispositivo. O ESP32 coleta entrada, mantém o histórico local, faz a requisição e apresenta a resposta.
- Aplicações nunca acessam GPIO ou SPI diretamente. Elas recebem serviços do núcleo.
- Estado real e indisponibilidade explícita são preferidos a telas simuladas.
- Operações de rede, SD, áudio e rádio devem rodar fora da tarefa de UI, sincronizadas por filas e mutexes.

## Estrutura atual

```text
src/
  core/       System (boot e laço principal), AppManager (pilha de apps, transições, barra de status, toasts), HealthMonitor (reinícios, modo de segurança, watchdog, memória, log do sistema, relatório), PowerManager (tela escurecida/desligada, CPU), HealthPolicy, PowerPolicy e DiagReport (lógica pura, testada no computador)
  hardware/   placa, SPI, display, entrada (encoder por interrupção, tarefa própria), LEDs, MicroSD, bateria, sondagem I2C, microfone PDM, alto-falante I2S, IR, PN532, CC1101 (só recepção), nRF24 (sonda), teste do MicroSD
  lab/        lógica do Hardware Lab sem hardware: IrCodec, Pn532Protocol, RadioMath, PowerStatus, AudioTools (tons e medidor de nível), SdPattern
  services/   Wi-Fi, console USB, configurações (NVS), relógio (NTP), lembretes (NVS), FileOps (operações no MicroSD, diário, jobs em fatias)
  net/        HttpsClient (TLS com pacote de CAs embutido, corpo em streaming, SSE/chunked)
  voice/      conversa falada: fila de som (PcmRing), base64, JSON em fluxo e WebSocket (Codec), sessão com a Live API (LiveSession); lógica pura, testada no computador
  ai/         AiConfig (preferências e chaves na NVS), AiService (tarefa de rede), ClaudeProvider, GeminiProvider, histórico JSONL, CodeBlocks (blocos de código das respostas)
  agent/      o que a IA pode fazer na placa: declaração das funções (ToolSpecs), leitura dos argumentos (JsonArgs), melodias, efeitos dos LEDs, lembretes, memória e permissão de pastas (lógica pura, testada no computador); Toolbox (executa uma função por vez) e Signals (LEDs e sons)
  terminal/   CommandLine (separação de argumentos, resolução de caminhos)
  usb/        KeyLayout (texto → teclas HID por layout), TransferProtocol (quadros, CRC, envio stop-and-wait), UsbService (troca de PHY, tarefas de digitação e de envio)
  phone/      aplicativo do celular: ScreenCodec (tela compactada) e Session (pedidos, arquivos) sem hardware e testados no computador; BleLink (Bluetooth LE), WifiLink (arquivos pela rede local, cifrados) e PhoneService (tarefa `celular`)
  script/     ScriptApi (interface C dos motores), PythonEngine (MicroPython), JsEngine (QuickJS-ng), ScriptSandbox (caminhos permitidos), ScriptRunner (tarefa do script e host)
  editor/     TextBuffer (documento por linhas sobre o MicroSD), Syntax (destaque), LineDiff (diferenças linha a linha)
  text/       previsão de letras e palavras em português e texto em edição (lógica pura)
  ui/         tema, Canvas (desenho em memória, sem hardware), Gfx (letras, ícones, componentes, envio só do que mudou), Mascot (mascote em pixels), ListView, Keyboard (previsão e grade), RichText (Markdown e TeX), FilePicker, Sheet (folha de ações e cartão de progresso)
  apps/       Início, Chat, Terminal (+ TerminalCommands), Ditado, IA (configurações), Arquivos, Editor, CodeViewer, CodeActions, Scripts (+ ScriptRunApp), USB (+ HidTypeApp, CdcSendApp), Hardware Lab (apps/lab: 11 telas de teste), Celular, Sistema, Configurações
  main.cpp    ponto de entrada Arduino mínimo
android/      aplicativo para Android: `protocol` (a outra ponta de `src/phone`, sem Android, testada contra o simulador) e `app` (Bluetooth, telas)
include/      contratos públicos dos módulos
data/cert/    pacote de autoridades raiz embutido no firmware
lib/          configuração dos motores de script (library.json, mpconfigport.h); as fontes vêm de tools/runtimes/fetch.sh
tools/        geração de fontes, geração do pacote de CAs, checagem estrutural, o receptor USB (tembed_receiver.py) e runtimes/fetch.sh (MicroPython e QuickJS-ng fixados)
tests/host/   testes de lógica compilados para o computador (AddressSanitizer e UBSan), executados no CI
```

## Boot

```text
boot
  -> Board: CS SPI inativos, I2C, domínio GPIO15 ligado
  -> HealthMonitor::begin: motivo do reinício + registro na RTC (falhas seguidas, sessão anterior, etapa onde o boot anterior parou); 3 falhas seguidas = modo de segurança
  -> Display ST7789 (HSPI) + backlight AW9364: título, versão e "Boot anterior parou em: …" quando houver
  -> cada etapa abaixo é marcada antes de rodar (System::step: RTC, serial e "Iniciando: <etapa>" na tela)
  -> apps na PSRAM
  -> Settings: carrega brilho, cores, encoder, fuso, LEDs, tempos de tela e economia de energia da NVS (tembed-cfg); opções do painel (inversão, ordem RGB/BGR)
  -> Input: encoder decodificado em interrupção (tabela de quadratura, passo com um detente inteiro contado de onde o botão parou, resto descartado após 200 ms parado, 6 ms de assentamento; hardware/EncoderLogic.h); tarefa "entrada" a cada 2 ms entrega os eventos numa fila: botões com clique e toque longo, aperto do encoder até 80 ms depois de um passo ignorado (de 80 a 150 ms vale como clique se o botão não girar mais), passos ignorados com o encoder apertado e até 30 ms depois de soltar
  -> RGB
  -> MicroSD no mesmo SPIClass do display + diretórios /T-EMBED-AI
  -> FileOps::recover: conclui uma troca de arquivo interrompida (diário), recupera conversas .tmp, limpa TEMP (pulado no modo de segurança)
  -> I2C passivo (PN532 / BQ27220 / BQ25896) e Battery somente leitura
  -> TimeService, WiFiService (redes da NVS; não conecta sozinho no modo de segurança; busca assíncrona esperada até 20 s (o núcleo desiste aos 6 s); conecta no ponto de acesso mais forte da busca (entre todas as redes ouvidas), por BSSID e canal, e tenta pelo nome as redes salvas que não apareceram; cada tentativa faz até 4 associações, julgadas pelos eventos do driver (associou, caiu e por quê); queda com conexão ativa volta direto ao mesmo roteador; aceita WPA (TKIP) e acima; país BR, canais 1 a 13; diagnóstico com dica em Configurações → Wi-Fi → Diagnóstico e `wifi diag`; economia do rádio só com a tela desligada)
  -> AiConfig (tembed-ai e tembed-keys), ConversationStore, AiService (cria a tarefa de IA no núcleo 0)
  -> SerialConsole
  -> UsbService: só carrega as preferências do teclado (tembed-usb); o USB continua no modo console
  -> CC1101: reset e SPWD (ocioso ele gasta cerca de 1,7 mA; dormindo, 200 nA)
  -> PowerManager, HealthMonitor::attach (registra o boot em LOGS/system.log quando o MicroSD está montado)
  -> Gfx: três quadros de 320 x 170 na PSRAM (desenho, o que está no display e a tela que sai na transição); SPI da tela a 80 MHz (40 no modo de segurança ou se escolhido em Tela)
  -> AppManager com o app Início na base da pilha
  -> HealthMonitor::finishBoot (limpa a etapa) e startWatchdog: o laço principal entra no watchdog de tarefas (30 s)
```

A imagem de diagnóstico `env:display_test` (`src/diag/display/`, fora do build principal) faz só a sequência do firmware de fábrica da LilyGo: domínio GPIO15, CS altos, TFT_eSPI em HSPI, backlight, e alterna quatro cores na tela e nos LEDs. O Web Flasher a oferece como "Gravar teste de tela". A imagem `env:wifi_test` (`src/diag/wifi/`) lê as redes salvas na NVS (só leitura), compara a busca do núcleo 2.0.17 com a busca de campos preenchidos, tenta três formas de conexão e testa DNS, HTTP e HTTPS com o pacote de certificados do firmware; o Web Flasher a grava sem apagar a flash ("Gravar teste de Wi-Fi") e lê o resumo pelo console.

## Laço principal

```text
System::tick (sem bloqueio):
  Input::poll -> AppManager::handle (app do topo; clique não tratado do botão de usuário volta)
  WiFiService / Battery / SerialConsole / TimeService / Rgb::tick
  ChatApp::service e TerminalApp::service (guardam a resposta da IA que terminou e avançam jobs de arquivo, mesmo com outro app na tela)
  AppManager::tick -> PowerManager (escurecer/desligar) e desenha somente quando o app pede (16 ms em animação, 1 s parado, nada com a tela desligada)
  HealthMonitor::tick (1 s): batimento na RTC, memória mínima, aviso de memória baixa, log do boot
  vTaskDelay: 1 tick com a tela ligada, 20 ms com ela desligada
```

### AppManager

- Pilha de até 8 apps. `push`/`pop`/`home` com transição deslizante de 240 ms. A tela nova é desenhada uma vez no começo; os quadros da transição só copiam pixels.
- Botão de usuário: clique volta um nível (se o app não consumir o evento); toque longo volta ao Início.
- Barra de status de 22 px: título do app à esquerda; faísca (IA trabalhando), relógio, sinal do Wi-Fi e bateria à direita. O MicroSD só aparece quando falta.
- Toasts com animação. Escurecer e desligar a tela ficam no `PowerManager` (o primeiro toque só acorda a tela).
- Cada quadro tem o tempo medido (desenho + envio ao display) e entregue ao `HealthMonitor` (média e pior caso no Sistema e no relatório).
- Os apps recebem um `Services` com ponteiros para display, entrada, LEDs, armazenamento, Wi-Fi, bateria, configurações, relógio, IA, histórico e microfone; nenhum app toca GPIO ou SPI diretamente.

### IA

- `AiService` é a única tarefa extra (núcleo 0, 16 KB de pilha, prioridade 2). Recebe um pedido por vez (chat, transcrição, lista de modelos, bate-papo falado ou leitura em voz alta), publica o estado em uma variável atômica e acumula o texto recebido sob mutex. A UI nunca espera a rede: ela lê o texto parcial a cada quadro.
- `HttpsClient` escreve o corpo em duas passagens (contagem e envio) e lê anexos do MicroSD em blocos, sempre com o `SpiBus` travado, porque o MicroSD divide o barramento com o display.
- Detalhes de endpoints, modelos e chaves em [API_INTEGRATION.md](API_INTEGRATION.md).

### Agente

- O `ChatApp` conduz a volta: manda o pedido com as funções, recebe as chamadas, entrega uma por vez à `Toolbox`, devolve os resultados e pede a continuação, até a IA terminar ou chegar a 15 rodadas.
- A `Toolbox` roda no laço principal, sem bloquear: cada função termina na hora ou avança a cada `tick` (script, NFC, rádio, busca de redes, pesquisa). Só ela decide o que precisa de confirmação; a resposta da IA nunca pula essa etapa.
- As funções do computador vão pelo cabo: a `Toolbox` manda o pedido com `UsbService::startTask`, o `VoiceLink` acompanha o andamento, junta os dados que voltam (texto ou JPEG) e mostra a pergunta do T-Embed PC, que é quem executa e decide o que confirmar.
- No Bate-papo, quem conduz é a `TalkApp`: a `LiveSession` copia os argumentos como vieram, entrega as chamadas ao laço principal e manda os resultados na tarefa de rede. Um número por conexão impede que um resultado antigo vá para uma sessão nova.
- `ReminderService` guarda os lembretes na NVS e o `AlertApp` abre sozinho na hora marcada, mesmo com a tela desligada.
- Funções, limites e segurança em [AGENT.md](AGENT.md).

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

### Celular

O aplicativo Android fala com a placa por Bluetooth LE; protocolo, segurança e limites em [PHONE_APP.md](PHONE_APP.md). A tarefa `celular` (núcleo 0) recebe os pedidos, lê e grava o MicroSD sob o `SpiBus` e compacta a tela. O laço principal só faz o que é dele, em `PhoneService::tick`: põe os giros e cliques na mesma fila do encoder, entrega o texto ao teclado aberto, copia a tela quando ela muda e publica o estado. O Bluetooth vem desligado, porque ocupa memória interna, e só liga com pelo menos 110 KB livres.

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

### Estabilidade e energia

- **Registro de boot na RTC** (`RTC_NOINIT_ATTR`, sobrevive a pânico, watchdog e reinício por software; some ao desligar): motivo do reinício, falhas seguidas, quanto tempo a sessão anterior durou, a última tela aberta e a menor memória interna livre. Um checksum separa um registro válido do lixo que a RTC tem ao ligar.
- **Modo de segurança**: pânico, watchdog e queda de tensão contam como falha; três seguidas antes de 60 s de uso estável fazem o próximo boot pular a conexão automática do Wi-Fi e a aplicação do diário de arquivos (os dois passos que mexem no rádio e no cartão antes de o usuário agir). LEDs âmbar, aviso na tela e linha no Sistema. "Reiniciar normalmente" (reinício por software) sai do modo.
- **Watchdog do laço**: o laço principal entra no watchdog de tarefas do ESP-IDF com 30 s; uma interface travada reinicia e fica registrada em vez de ficar parada. Operações longas dentro de uma passada (salvar um arquivo de 8 MB, carregar uma conversa longa) alimentam o watchdog.
- **Apps na PSRAM**: os objetos dos apps ficam em `PsramBox` (criados no `setup()`, depois que a PSRAM é iniciada), porque só a tarefa da interface os usa. Drivers, filas, mutexes e tudo o que uma interrupção toca continuam na RAM interna. O CI mostra os 30 maiores símbolos da RAM interna a cada build.
- **Memória**: memória interna livre e maior bloco a cada segundo; níveis "baixa" (menos de 24 KB ou bloco menor que 10 KB) e "crítica" (12 KB / 4 KB) com aviso uma vez por mudança e linha no log.
- **Log do sistema**: `/T-EMBED-AI/LOGS/system.log` (boots, falhas da sessão anterior, memória, relatórios salvos), até 64 KB, com um arquivo anterior (`system-anterior.log`).
- **Relatório de diagnóstico** (Sistema → Salvar relatório, `diag` no terminal e no console serial): firmware, boot, memória, pilhas das tarefas, tempo por quadro, MicroSD, energia, rede e IA, barramentos. Não contém senhas, chaves, nomes de rede nem o MAC (o `check-project` confere).
- **Tela e CPU** (`PowerManager`): ligada → escurecida (padrão 60 s) → desligada (padrão 5 min): backlight desligado, ST7789 em sleep (DISPOFF + SLPIN), LEDs apagados, nenhum quadro desenhado e, com "Economia de energia", CPU a 80 MHz (240 e 80 MHz mantêm o APB em 80 MHz, então SPI, I2C, I2S, LEDC e Wi-Fi não mudam). Os apps continuam rodando. Apps com `keepAwake()` ou `ownsBacklight()` seguram a tela ligada.
- **Periféricos parados**: CC1101 em SPWD desde o boot; o nRF24 já liga em power-down e o CE fica baixo; o PN532 fica no modo de baixo consumo até o Lab iniciá-lo; I2S e IR só ligados no uso.

### Texto rico

`RichText` diagrama a resposta em linhas: títulos, listas, citações, regras, blocos de código com fundo, tabelas em fonte mono, **negrito**, `código` e matemática (`$…$`, `\(…\)`, `$$…$$`), que é convertida de TeX para Unicode (frações, índices, raízes, letras gregas, ℝ, ∑, ∫…). Caracteres que as fontes não têm são trocados por equivalentes ou descartados, nunca viram quadrados.

### Teclado virtual

App empilhável que devolve o texto por callback (`ui/Keyboard`). `Options::kind` diz o que se escreve: `kText` (frases), `kPlain` (nomes e buscas) ou `kCode` (comandos, código, IDs; senhas também). Tem duas formas:

- **Previsão** (`kText`, `kPlain`). As teclas formam um anel. No meio de uma palavra o giro começa na letra mais provável: à direita, as outras 6 prováveis; à esquerda, até 3 palavras inteiras. Entre palavras aparecem as 14 iniciais mais comuns, em ordem alfabética e sempre no mesmo lugar, com o início no meio. As 42 teclas fixas (a–z, 0–9, pontuação) completam o anel. Em `kText` a primeira letra da frase sai maiúscula, a palavra aceita ganha um espaço, a pontuação toma o lugar dele e "nao" vira "não" no fim da palavra; o botão de usuário desfaz.
- **Grade** (`kCode`, senhas, acentos e símbolos). Escolhe-se a linha e depois a tecla. Categorias `abc`, `àé`, `123`, `</>`, `mat` e `TeX`, uma linha de números e uma de funções. Modo senha mostra apenas pontos.

Segurar o encoder abre o menu, com enviar primeiro. A lógica fica em `text/SmartEntry` (texto, cursor, anel) e `text/WordPredictor` (busca na lista de palavras), sem Arduino e testadas no computador. A lista, `data/words/pt.bin`, tem 24 mil palavras ordenadas sem acento, com a frequência de cada uma e um modelo de letras para o que não está nela; ocupa 247 KB da flash e é lida de lá. Nada do que se escreve é guardado ou enviado para prever. Gerada por `tools/gen_words.py`.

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
| celular (`celular`, implementada) | 0 | estado e texto sob `portMUX`, quadro da tela por variáveis atômicas, `SpiBus` | só existe com o Bluetooth ligado |
| script (`script`, implementada) | 0 | saída sob mutex, `input()` por semáforo, parada por variável | só depois de "Executar agora"; para ao sair da tela |

O laço principal (`loopTask`) está no watchdog de tarefas (30 s). As demais tarefas cedem a CPU (`vTaskDelay`) para o IDLE do núcleo 0, que também é vigiado. O relatório de diagnóstico mostra a menor folga de pilha de cada tarefa.

As demais tarefas só serão criadas quando uma fase precisar delas e depois da medição de uso de RAM na placa.

## Dados persistentes

- MicroSD: conversas JSONL, documentos, projetos, scripts, cache, logs (`LOGS/system.log` e relatórios de diagnóstico), temporários e backups dentro de `/T-EMBED-AI`. Recentes do editor em `/T-EMBED-AI/CONFIG/recent.txt`; diário de troca em `/T-EMBED-AI/CONFIG/commit.journal`.
- NVS: redes Wi-Fi conhecidas (namespace `tembed-wifi`, até 5), configurações da interface (`tembed-cfg`), preferências de IA (`tembed-ai`), chaves de API (`tembed-keys`), preferências do teclado USB (`tembed-usb`: layout, velocidade, quebra de linha, tabulação, recuo) e Bluetooth ligado ou não (`tembed-phone`), celulares pareados (guardados pelo NimBLE), permissões padrão dos scripts (`tembed-script`: arquivos, LEDs, tempo máximo, memória). A NVS não é criptografada: acesso físico à flash permite extrair senhas e chaves. Ativar criptografia de flash exige queimar eFuses (irreversível): depois disso só imagens criptografadas podem ser gravadas e o Web Flasher atual deixa de servir. Decisão da Fase 9: não ativar enquanto a placa não for validada; fica como escolha do usuário depois dos testes físicos.
- Flash interna: apenas NVS e armazenamento técnico do firmware; não contém chats nem chaves em texto simples.
- Memória RTC: o registro de boot do `HealthMonitor` (sem dados do usuário).

## Renderização

A interface não usa LVGL. O TFT_eSPI só inicializa o painel e recebe os pixels; o resto é do firmware:

- **`Canvas`** desenha em memória (RGB565 na ordem de bytes do painel): retângulos, cantos arredondados, círculos, linhas e máscaras de alfa, tudo com borda suave misturada com o que já está no quadro. Não toca no hardware, então o mesmo código gera as imagens do simulador.
- **`Gfx`** escreve texto a partir das tabelas de `include/ui/fonts/` (busca binária por caractere, sem cópia para a RAM), desenha ícones e componentes (cartão, etiqueta, dica, barra, onda de voz) e envia ao display **só as linhas e colunas que mudaram** em relação ao quadro anterior.
- **SPI da tela a 80 MHz** na interface (o Bruce usa essa velocidade nesta placa). Um quadro inteiro leva cerca de 11 ms em vez de 22; um passo numa lista envia uns 6% da tela por quadro. O boot, o teste de tela e o modo de segurança ficam em 40 MHz, e Configurações → Tela → "Velocidade da tela" volta para 40.
- **Ordem de cores BGR**, a da LilyGo e do Bruce (`include/TftSetup.h`).
- Um quadro só é desenhado quando o app pede (mudança, animação, toast) ou a cada 1 s para o relógio; com a tela desligada nenhum quadro é desenhado. O tempo de cada quadro aparece no Sistema e no relatório de diagnóstico, para medir na placa em vez de estimar.

As fontes e os ícones são descritos em [FONTS.md](FONTS.md).

### Identidade visual

Tema escuro quente (`include/ui/Theme.h`): fundo quase preto, texto creme, um só destaque, a terracota `#D97757`. Verde, amarelo e vermelho só para estado. Títulos em serifa (Source Serif 4), interface em Inter, código em DejaVu Sans Mono. O mascote (`include/ui/Mascot.h`) mostra o que a placa está fazendo: parado, ouvindo, pensando, contente ou com problema. Toda tela com ação diz no rodapé o que o clique, o giro e o botão fazem (`Gfx::hint`).

### Simulador

`bash tests/sim/run.sh [pasta]` compila as telas reais para o computador (C++11, com ASan e UBSan), com serviços de mentira em `tests/sim/`, percorre os apps e grava um PNG de cada tela e GIFs das animações. Ele falha se o painel ficar diferente do quadro depois de um envio parcial, se um passo de lista enviar pixels demais ou se um texto das telas usar um caractere que as fontes não têm. O CI roda o simulador e guarda as imagens no artefato `telas`. Ele não mede a velocidade da placa.

## Próximo marco

As fases 0 a 9 estão completas no código (1.1.0-rc.10). O próximo marco é a validação física: o roteiro está em [TEST_PLAN.md](TEST_PLAN.md) e os critérios em [VALIDATION.md](VALIDATION.md). A versão 1.0.0 só sai depois desses testes, com as correções que eles mostrarem.
