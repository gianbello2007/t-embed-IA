# USB: teclado e envio de arquivos (Fase 6)

O app **USB** (Início → USB) transforma a placa em um teclado USB para digitar textos e códigos no computador e envia arquivos do MicroSD para o computador por uma porta de dados USB, com um programa receptor em Python. Nada disso foi validado na placa física ainda: a compilação no CI não prova o funcionamento (veja o protocolo de teste em [VALIDATION.md](VALIDATION.md#fase-6-usb)).

## Dois modos

O ESP32-S3 tem dois controladores USB que dividem o mesmo PHY (os pinos D+ e D− do conector):

| Modo | Controlador | O computador vê | Para quê |
| --- | --- | --- | --- |
| Console (padrão no boot) | USB Serial/JTAG | `USB JTAG/serial debug unit`, VID `303A` PID `1001` | Web Flasher, console serial (Wi-Fi, chaves, log), gravação |
| USB (ligado pelo usuário) | USB-OTG com TinyUSB | `T-Embed AI`: teclado HID + porta serial CDC, VID `303A` PID `4005` | digitar no computador, enviar arquivos |

O firmware sempre liga no modo console (`ARDUINO_USB_MODE=1`, conferido pelo `tools/check-project.mjs`). **Ativar modo USB** move o PHY para o USB-OTG até reiniciar: o console serial e o Web Flasher deixam de responder. **Voltar ao modo console** (no app USB) devolve os pinos ao USB Serial/JTAG com a mesma sequência que o núcleo Arduino usa antes de entrar no modo de gravação e reinicia a placa. Se o console não voltar, desligue e ligue a placa.

O PID `4005` é o PID que a Espressif reserva para dispositivos TinyUSB com CDC + HID sob o VID dela (`0x4000` com os bits das classes CDC e HID). Ele é diferente do PID do console, então o computador não confunde os dois modos.

## Teclado (HID)

### Layouts

Um teclado USB envia posições de tecla, não caracteres; quem transforma a posição em caractere é o layout configurado no computador. Por isso o layout escolhido na placa precisa ser o mesmo do computador.

| Layout | Acentos | Observações |
| --- | --- | --- |
| Português (Brasil ABNT2) | teclas mortas ´ ` ^ ~ ¨ (á à â ã ä, maiúsculas, ñ, ý, ÿ), ç na própria tecla | `/` sai pela tecla `/` do teclado numérico, que dá o mesmo caractere em qualquer layout; `?` usa a tecla ABNT2 ao lado do Shift direito. AltGr: ¹ ² ³ £ ¢ ¬ § ª º |
| Inglês (EUA) | não tem | acentos e ç são pulados e contados na prévia |
| Inglês (EUA internacional) | teclas mortas ' ` ^ ~ " | `'` e `"` saem como tecla morta + espaço; ç, Ç, €, ß, ¿, ¡, ², ³ por AltGr |

As tabelas seguem os layouts do Windows e do Linux. No macOS os layouts "Brasileiro" e "ABC – Internacional" põem vários símbolos em outras teclas, então os resultados podem diferir; teste com um texto curto antes. Aspas e travessões tipográficos (“ ” ‘ ’ – —) viram os equivalentes ASCII e `…` vira `...`. Qualquer outro caractere que o layout não tem (emoji, CJK, setas, símbolos matemáticos) é **pulado e contado**; a prévia mostra quantos e quais. Nada é trocado em silêncio.

### Segurança

- Nada é digitado sem a tela de prévia: o texto, o layout, a velocidade, o tempo estimado, os caracteres que serão pulados e um aviso quando há quebras de linha.
- A digitação só começa em **Digitar agora**, depois de uma contagem de 3 segundos para você clicar na janela certa. Qualquer tecla da placa cancela a contagem.
- **Nenhum Enter final é enviado**: as quebras de linha no fim do texto são removidas, então um comando nunca é executado sozinho. Quebras no meio do texto viram Enter (padrão), Shift+Enter (útil em chats) ou espaço; a prévia avisa que, num terminal, cada linha vira um comando.
- A digitação acontece só com a tela aberta. Sair dela cancela na hora, e a placa sempre solta todas as teclas e modificadores no fim.
- Não há digitação em segundo plano, agendada ou disparada por IA. As teclas avulsas (Enter, Tab, Esc, setas, Ctrl+C/V/X/Z/A/S, Alt+Tab) só saem quando você escolhe uma na lista.
- Se o cabo sai ou o computador entra em repouso, a digitação pausa e espera; Caps Lock ligado no computador aparece na tela (o computador informa o estado das luzes do teclado).

### Velocidade

Cinco níveis: 8, 15, 30, 60 e 120 teclas por segundo. Cada tecla é pressionada por metade do período e solta no resto. Acentos com tecla morta contam duas teclas. Durante a digitação, girar o encoder muda a velocidade na hora. Programas lentos ou acesso remoto podem perder teclas nos níveis mais altos: use "lenta" se aparecerem letras faltando.

### Onde digitar

- Início → USB → **Digitar texto…** (teclado virtual) ou **Digitar arquivo…** (até 64 KB, só texto).
- Arquivos → folha de ações → **Digitar no computador**.
- Editor → menu → **Digitar no computador** (o texto como está na tela).
- Visualizador de código (Chat e Terminal) → **Digitar no computador**.
- Terminal: `usb type <n>` (bloco de código n) ou `usb type <arquivo>`.

## Envio de arquivos (CDC)

### No computador

1. Instale o Python 3 e o pyserial: `pip install pyserial`.
2. Baixe [`tools/tembed_receiver.py`](../tools/tembed_receiver.py) (também disponível na página do Web Flasher).
3. Ative o modo USB na placa e rode:

```text
python tembed_receiver.py --pasta Recebidos
```

Opções: `--porta COM5` ou `--porta /dev/ttyACM0` (sem ela, o programa procura a placa pelo VID/PID e espera até ela aparecer), `--sobrescrever` (substitui em vez de criar `nome (2).ext`), `--uma-vez` (sai depois do primeiro arquivo) e `--listar` (mostra as portas).

O receptor aceita vários arquivos seguidos, mostra o progresso e a velocidade e:

- grava em `nome.part` e só renomeia para o nome final depois que o tamanho e o CRC-32 conferem;
- usa só o nome do arquivo (sem pastas), tira caracteres proibidos no Windows, macOS e Linux e evita nomes reservados (`CON`, `COM1`...);
- nunca sobrescreve: um nome repetido vira `nome (2).ext`;
- recusa o arquivo quando falta espaço em disco;
- apaga o parcial se a placa cancelar, se a transferência parar por 15 s ou se o programa for fechado.

Abrir a porta liga o DTR (a placa só envia com um programa conectado) e mantém o RTS desligado; a placa também ignora os sinais de reinício pela porta de dados.

### Na placa

Início → USB → **Enviar arquivo ao computador…**, Arquivos → **Enviar ao computador** ou `usb send <arquivo>` no Terminal. A tela mostra "Aguardando o receptor" até o programa responder, depois o progresso, a velocidade e os blocos reenviados, e por fim o nome com que o arquivo foi salvo. O botão de usuário cancela (o receptor apaga o parcial).

### Protocolo (versão 1)

Todos os números em little endian. Cada quadro:

```text
A5 5A | tipo (1) | seq (4) | tamanho (2) | dados (0..4096) | CRC-32 (4)
```

O CRC-32 (o mesmo do zlib) cobre de `tipo` até o fim dos dados. Um quadro com CRC errado é descartado e o leitor procura o próximo `A5 5A` dentro dos bytes já recebidos.

| Tipo | Código | Quem envia | Dados |
| --- | --- | --- | --- |
| HELLO | `01` | receptor | `TEMBED-RX` + versão |
| HELLO_ACK | `02` | placa | versão, tamanho do bloco (u16), nome da placa |
| OFFER | `10` | placa | id (u32), tamanho (u32), bloco (u16), tamanho do nome (u8), nome UTF-8 |
| ACCEPT | `11` | receptor | id, nome com que vai salvar |
| REJECT | `12` | receptor | id, motivo |
| DATA | `20` | placa | `seq` = índice do bloco; até 4096 bytes |
| ACK | `21` | receptor | `seq` = bloco confirmado; id |
| NAK | `22` | receptor | `seq` = bloco esperado; id |
| END | `30` | placa | id, tamanho, CRC-32 do arquivo inteiro |
| DONE | `31` | receptor | id, estado (0 ok, 1 CRC, 2 tamanho, 3 erro de gravação), nome salvo |
| CANCEL | `40` | qualquer um | id, motivo |

Fluxo: o receptor manda HELLO a cada segundo enquanto está ocioso; a placa sempre responde HELLO_ACK e, se há um envio esperando, OFFER. Depois de ACCEPT, os blocos vão um de cada vez (stop-and-wait): o próximo só sai depois do ACK do anterior. Um bloco sem resposta em 1,5 s ou com NAK é reenviado, até 6 vezes seguidas; o receptor responde de novo a um bloco repetido sem gravá-lo duas vezes e pede o bloco esperado (NAK) assim que detecta um quadro danificado. END leva o CRC dos blocos confirmados, e DONE fecha o envio. Um DONE perdido é reenviado quando o END se repete.

Os comandos de voz para o computador usam o mesmo protocolo, com quatro tipos a mais: veja [PC_VOICE.md](PC_VOICE.md#protocolo).

### Testes no computador

`bash tests/host/run.sh` (também no CI) roda:

- `test_usb`: tabelas dos três layouts, conversão de texto (acentos, tabulação, recuo, quebras, caracteres sem tecla, UTF-8 inválido), quadros, CRC, ressincronização e a máquina de estados da placa com um receptor de teste e relógio simulado (bloco perdido, NAK, arquivo vazio, recusa, cancelamento dos dois lados, receptor mudo, erro de leitura do MicroSD).
- `test_transfer.py`: o código de transferência da placa (`tests/host/cdc_sim.cpp`, o mesmo `TransferProtocol.cpp` do firmware) conversa por um pipe com o **receptor Python real**. Cenários: seis arquivos de 0 a 100 KB, linha com quadros perdidos e corrompidos nos dois sentidos, nomes perigosos e repetidos, `--sobrescrever` e cancelamento na placa.

Esses testes provam a lógica, não o USB de verdade: a troca de PHY, a enumeração, os relatórios HID e a porta CDC só podem ser conferidos na placa.

## Limitações conhecidas

- O modo USB dura até reiniciar; não dá para usar o console serial e o teclado ao mesmo tempo (limitação do PHY único do ESP32-S3).
- Layouts do macOS não foram mapeados; AZERTY e outros layouts não são suportados.
- Textos e arquivos para digitar vão até 64 KB; para arquivos maiores, use o envio.
- O envio é um arquivo por vez, de até 4 GB (tamanho em 32 bits). A velocidade depende do MicroSD e do computador.
- O protocolo não criptografa nada: qualquer programa aberto na porta da placa pode receber o arquivo oferecido. Envie só com o seu receptor aberto.
