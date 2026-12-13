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
  hardware/   placa, SPI, display, entrada (encoder por interrupção), LEDs, MicroSD, bateria, sondagem I2C
  services/   Wi-Fi, console USB, configurações (NVS), relógio (NTP)
  ui/         tema, Gfx (fontes suaves, ícones, componentes, animações), ListView, teclado virtual, fontes geradas
  apps/       Início (relógio e carrossel), Sistema, Configurações
  main.cpp    ponto de entrada Arduino mínimo
include/      contratos públicos dos módulos
tools/        geração de fontes e checagem estrutural
```

## Boot

```text
boot
  -> Settings: carrega brilho, cores, encoder, fuso, LEDs e tempo de tela da NVS (tembed-cfg)
  -> Board: CS SPI inativos, I2C, domínio GPIO15 ligado
  -> Input: encoder decodificado em interrupção (tabela de quadratura), botões com clique e toque longo
  -> RGB + Display ST7789 (HSPI) + backlight AW9364 + opções do painel (inversão, ordem RGB/BGR)
  -> MicroSD no mesmo SPIClass do display + diretórios /T-EMBED-AI
  -> I2C passivo (PN532 / BQ27220 / BQ25896) e Battery somente leitura
  -> WiFiService (redes da NVS), TimeService (NTP quando houver rede), SerialConsole
  -> Gfx: sprite de quadro 320 x 170 na PSRAM + sprite de captura para transições
  -> AppManager com o app Início na base da pilha
```

## Laço principal

```text
System::tick (sem bloqueio):
  Input::poll -> AppManager::handle (app do topo; clique não tratado do botão de usuário volta)
  WiFiService / Battery / SerialConsole / TimeService / Rgb::tick
  AppManager::tick -> desenha somente quando o app pede (16 ms em animação, 1 s parado)
```

### AppManager

- Pilha de até 8 apps. `push`/`pop`/`home` com transição deslizante de 220 ms entre um instantâneo do quadro anterior e o novo.
- Botão de usuário: clique volta um nível (se o app não consumir o evento); toque longo volta ao Início.
- Barra de status de 18 px: título do app à esquerda; relógio, MicroSD, sinal do Wi-Fi e bateria à direita.
- Toasts com animação, escurecimento da tela após o tempo configurado (o primeiro toque só acorda a tela).
- Os apps recebem um `Services` com ponteiros para display, entrada, LEDs, armazenamento, Wi-Fi, bateria, configurações e relógio; nenhum app toca GPIO ou SPI diretamente.

### Teclado virtual

App empilhável que devolve o texto por callback. Categorias `abc`, `àé`, `123`, `</>`, `∑` e `TeX`, com Shift; linha de funções (⇧, espaço, ⌫, ←, →, ↵, OK). Encoder gira com aceleração, clique digita, toque longo troca de categoria; botão de usuário apaga e, com toque longo, cancela. Modo senha mostra apenas pontos.

## Concorrência planejada

| Tarefa | Núcleo sugerido | Comunicação | Requisito |
| --- | ---: | --- | --- |
| UI (AppManager) | 1 | fila de UI | nunca bloquear em rede, SD ou áudio |
| eventos de entrada | 1 | `Queue<InputEvent>` | debounce e repetição contextual |
| rede/IA | 0 | filas de requisição/resposta | HTTPS, timeouts e cancelamento |
| armazenamento | 0 | fila de jobs + `SpiBus` | leitura por streaming, escrita atômica |
| captura/reprodução de áudio | 0 | buffer PSRAM + fila | sem competir com renderização |
| USB | 0 | fila de frames/comandos | confirmação do usuário para ações |

O detalhe de stacks, prioridades e afinidade será fechado depois da medição de uso de RAM na placa. A criação prematura de tarefas não é aceitável.

## Dados persistentes

- MicroSD: conversas JSONL, documentos, projetos, scripts, cache, logs, temporários e backups dentro de `/T-EMBED-AI`.
- NVS: redes Wi-Fi conhecidas (namespace `tembed-wifi`, até 5) e configurações da interface (`tembed-cfg`). A NVS ainda não é criptografada; chaves de API seguirão a mesma regra e a criptografia de flash/NVS será avaliada antes da Fase 3 terminar.
- Flash interna: apenas NVS e armazenamento técnico do firmware; não contém chats nem chaves em texto simples.

## Renderização

A interface usa TFT_eSPI diretamente, sem LVGL: cada quadro é desenhado em um sprite de 16 bits na PSRAM e enviado inteiro ao display (cerca de 22 ms a 40 MHz), o que elimina cintilação e permite transições. As fontes suaves são descritas em [FONTS.md](FONTS.md).

## Próximo marco

Fase 3: chat com IA remota (Claude e Gemini) com streaming, histórico no MicroSD e chaves de API na NVS.
