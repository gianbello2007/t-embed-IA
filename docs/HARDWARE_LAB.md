# Hardware Lab (Fase 8)

O Hardware Lab é o banco de testes da placa. Abra pelo Início (ícone de frasco, entre USB e Sistema) ou pelo comando `lab` do terminal. Cada parte tem uma tela própria; o que liga um periférico (microfone, alto-falante, campo NFC, receptor CC1101, receptor IR) só fica ligado enquanto a tela está aberta e é desligado ao sair.

Nada aqui foi validado na placa física ainda. O roteiro de teste está em [VALIDATION.md](VALIDATION.md#protocolo-de-teste-físico-da-fase-8).

## Regras de segurança

| Parte | O que o firmware faz | O que ele nunca faz |
| --- | --- | --- |
| CC1101 | Identifica o chip (PARTNUM, VERSION, MARCSTATE), configura um receptor ASK/OOK e mede o nível de RF (RSSI) em 315, 433,92, 868,35 ou 915 MHz, com a chave de antena da placa | Transmitir. O driver não tem os comandos STX/SFSTXON/SFTX, não escreve na PATABLE nem no FIFO de transmissão (`writeRegister` recusa endereços ≥ 0x30) |
| nRF24L01+ | Só quando você pede: lê registradores, escreve e restaura um valor de teste, liga o modo de espera e desliga | Ligar o CE (o rádio nunca entra em TX ou RX) ou carregar dados para enviar |
| PN532 | Lê a versão do chip e identifica cartões ISO 14443-A: UID, ATQA, SAK e o tipo provável | Ler a memória do cartão, autenticar, gravar ou emular cartões. O campo de RF é desligado ao sair da tela |
| Infravermelho | Recebe e decodifica NEC, NEC estendido, Samsung32 e Sony SIRC; mostra os pulsos de qualquer outro controle | Enviar listas de códigos ou repetir em laço. Só reenvia **uma vez** o último código decodificado do seu controle, depois de duas confirmações ("Use só em aparelhos seus") |
| Bateria | Lê o BQ27220 (comandos padrão) e os registradores de estado do BQ25896 | Escrever qualquer registrador: o carregador fica na configuração de fábrica |

`tools/check-project.mjs` falha no CI se alguma dessas garantias for quebrada no código (strobes de transmissão no CC1101, CE em nível alto ou comandos de payload no nRF24, comandos de troca de dados no PN532, envio de IR fora da tela de confirmação).

## Seções

| Seção | Testes | Driver |
| --- | --- | --- |
| Display | Cores sólidas (9), gradientes R/G/B/cinza e arco-íris, xadrez de 1 pixel, linhas, grade com borda, orientação com os quatro cantos, brilho 1–16 do AW9364 (volta ao valor das Configurações ao sair), animação com contador de quadros por segundo | `Display`, `Gfx` |
| Encoder e botões | Mostrador que gira com o encoder, contadores de passos em cada sentido, cliques, pressionar longo e botão voltar. Para sair, segure o botão voltar | `Input` |
| LEDs RGB | Um LED por vez (para conferir a ordem 1–8), vermelho, verde, azul, branco, arco-íris girando, apagados. A tela mostra o que os LEDs devem exibir | `Rgb` (mesmo modo exclusivo dos scripts) |
| Microfone | Grava 5 s e mostra pico, volume médio (RMS), ruído de fundo (janela de 50 ms mais silenciosa), offset DC e amostras cortadas, com um veredito; ouvir no alto-falante e salvar o WAV em `FILES` | `Microphone` (PDM no I2S0) |
| Alto-falante | Tom de 440 Hz e de 1 kHz, varredura de 100 Hz a 7 kHz, escala de dó maior, última gravação do microfone, volume 0–100% (curva perceptiva) | `Speaker` (MAX98357A no I2S1, alimentado pelo fio de 3,3 V compartilhado) |
| NFC | Estado do PN532 (versão do firmware, chip 0x32), espera de cartão com animação, UID, tamanho do UID, ATQA, SAK e tipo provável (MIFARE Classic 1K/4K, Mini, Plus, Ultralight/NTAG, DESFire, cartões ISO 14443-4). Apertar reinicia o PN532 pelo pino de reset | `Pn532` (I²C 0x24, sem bloquear a interface) |
| CC1101 | Identificação após reset, faixa de antena, medição contínua do nível de RF com histórico e pico | `Cc1101` (SPI compartilhado, CS 12) |
| nRF24 | Explicação do módulo opcional e sonda sob confirmação: STATUS, CONFIG, SETUP_AW, RF_CH, escrita e leitura, ligar em espera; veredito (presente, ausente com 0xFF/0x00, inconsistente) | `Nrf24` (CS 44, CE 43) |
| Infravermelho | Receptor ligado enquanto a tela está aberta; linha do tempo dos pulsos, protocolo, endereço, comando, bits, repetição; reenviar o último código com confirmação | `IrTransceiver` (interrupção no GPIO1, portadora LEDC no GPIO2) |
| Bateria | Carga, tensão, corrente instantânea e média, potência média, temperaturas, capacidade restante, total e de projeto, saúde, ciclos, tempos até vazia e cheia, estado do medidor, carga pedida, entrada USB, estado da carga, alimentação boa, VSYS, falhas e identificação do BQ25896. Atualiza a cada segundo | `Battery::readDetails` |
| MicroSD | Estado, tipo (SDSC, SDHC/SDXC, MMC), tamanho, espaço usado, conferência das 16 pastas do sistema, teste de gravação e leitura de 512 KB com verificação byte a byte e velocidade em KB/s, criar pastas que faltam, remontar | `SdBench`, `Storage`, `FileOps` |

## Decisões de projeto

- **IR sem RMT.** O FastLED usa o periférico RMT para os WS2812. Para não disputar canais nem interrupções, a recepção usa uma interrupção de borda com carimbo de tempo em microssegundos e a transmissão usa uma portadora LEDC de 38 kHz (40 kHz no Sony) ligada e desligada no tempo de cada pulso. A tolerância de decodificação é 30% + 120 µs, que cobre o alongamento típico das marcas nos receptores.
- **PN532 sem bloquear.** Cada comando é enviado, a confirmação e a resposta são lidas em quadros seguintes (o byte de estado 0x01 do I²C diz quando há resposta). O número de tentativas de ativação passiva é limitado (RFConfiguration MaxRetries = 0x10), então cada busca termina sozinha e a tela continua fluida.
- **CC1101 só em recepção.** A configuração de medição usa modo serial assíncrono (sem FIFO, então não há estouro), filtro de canal de 203 kHz, calibração automática ao sair do IDLE e os valores de FSCAL/TEST recomendados para cristal de 26 MHz. O RSSI usa o offset de 74 dB do datasheet. Ao sair, o chip vai para SPWD (cerca de 200 nA).
- **Alto-falante sem travar.** O driver I2S só existe enquanto algo toca e é alimentado pela tarefa da interface com escritas não bloqueantes; um bloco que não coube espera o próximo quadro, então nada se perde.
- **MicroSD em fatias.** O teste grava e lê um bloco de 8 KB por quadro com a trava do SPI só durante o bloco, então o display continua desenhando e o teste pode ser cancelado.
- **Lógica testável.** Decodificação de IR, quadros do PN532, contas do CC1101 e do nRF24, decodificação do BQ25896/BQ27220, gerador de tons, medidor de nível e padrão do MicroSD ficam em `src/lab/` sem dependência de hardware e são testados no computador por `tests/host/test_lab.cpp` (CI).

## Limitações conhecidas

- A medição de RF do CC1101 é um indicador de nível, não um analisador de espectro calibrado.
- O receptor IR entrega o sinal já demodulado: a frequência da portadora do controle não pode ser medida.
- Volume e qualidade do alto-falante dependem do ganho fixo do MAX98357A na placa; o firmware só escala as amostras.
- Os valores de corrente média, potência e ciclos dependem do aprendizado do BQ27220 (precisam de alguns ciclos completos para ficarem estáveis).
