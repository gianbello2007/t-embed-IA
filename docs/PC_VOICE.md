# Voz no PC

Falar no microfone da placa e o computador (Windows 10 ou 11) fazer: "abra o Chrome e pesquise receita de pão", "entre no YouTube", "coloque o volume em 30".

```text
placa: microfone → WAV ──cabo USB (CDC)──▶ T-Embed PC: Whisper → texto → plano → ações
placa: tela ◀── estado, pergunta, resultado ── T-Embed PC
```

O caminho é o cabo USB, então nada aqui depende do Wi-Fi da placa. O computador precisa de internet para instalar, para abrir sites e para as frases que vão ao Claude.

## Partes

| Onde | O quê |
| --- | --- |
| `src/apps/PcVoiceApp.cpp` | tela "Voz no PC": grava, envia, mostra o andamento, confirma |
| `src/usb/VoiceLink.cpp` | estados do comando na placa (lógica pura, testada no computador) |
| `src/usb/UsbService.cpp` | `startVoice()` manda a gravação da PSRAM pelo mesmo protocolo dos arquivos |
| `pc/tembed_pc/link.py` | conversa com a placa; também recebe arquivos, no lugar do `tembed_receiver.py` |
| `pc/tembed_pc/speech.py` | fala → texto com o Whisper `small`, no próprio computador |
| `pc/tembed_pc/phrases.py` | entende os pedidos comuns sem internet e sem chave |
| `pc/tembed_pc/claude.py` | frases livres → plano, com a API do Claude |
| `pc/tembed_pc/actions.py` | a lista fechada do que pode ser feito, com validação |
| `pc/tembed_pc/tasks.py` | os pedidos da IA do Chat, com validação e o que precisa de confirmação |
| `pc/tembed_pc/windows.py` | executa no Windows |

A API do Claude não recebe áudio; por isso a transcrição é feita no computador. O modelo de voz roda no PC, nunca na placa.

## O que ele faz

- abre programas do menu Iniciar, sites (pelo nome ou "ponto com") e pastas do usuário;
- pesquisa no Google, YouTube, Imagens, Maps, Wikipédia e Mercado Livre, no navegador citado ou no padrão;
- digita na janela ativa e usa atalhos (copiar, colar, nova aba, fechar aba, tela cheia, captura de tela…);
- controla música e volume, bloqueia, suspende, desliga e reinicia.

Ele não vê a tela: "clique no primeiro resultado" não funciona.

O mesmo programa atende a IA do Chat, que faz mais: vê a tela, lê o texto copiado, cola e salva textos. Veja [AGENT.md](AGENT.md#funções-do-computador).

## Segurança

- Nem a fala nem o Claude rodam comandos: tudo passa por `actions.build()`, que só aceita a lista acima, endereços `http`/`https` e pastas conhecidas. O `tools/check-project.mjs` impede execução de linha de comando no programa.
- Desligar, reiniciar, suspender, fechar janela e teclar Enter (sozinho ou depois de um texto) pedem **Fazer** na placa. A opção já marcada é **Cancelar**, e sem resposta em 60 s nada acontece. Desligar e reiniciar ainda esperam 30 s: "cancele o desligamento".
- O botão de usuário cancela em qualquer etapa; uma ação que já começou termina.
- A gravação é apagada do computador assim que o pedido acaba. Só o texto reconhecido vai para a API do Claude, e só quando a frase foge dos pedidos comuns. O modelo padrão, Opus 5.6, exige que a Anthropic guarde os pedidos por 30 dias; dá para trocar de modelo na janela.
- A chave do Claude fica no Gerenciador de Credenciais do Windows.
- Quem está com a placa na mão e ligada ao computador pode comandá-lo, como com um teclado.

## Protocolo

Quadros do [protocolo USB](USB.md#protocolo-versão-1), com estes tipos a mais. O programa se apresenta com `HELLO` = `TEMBED-PC`.

| Tipo | Código | Quem envia | Dados |
| --- | --- | --- | --- |
| VOICE_OFFER | `13` | placa | igual ao OFFER; o resto do envio é o de um arquivo |
| VOICE_STATE | `50` | PC | id (u32), etapa, passo e total (u8), tamanho da fala (u16), fala, detalhe; `seq` cresce a cada estado |
| VOICE_ACK | `51` | placa | id; `seq` do estado recebido |
| VOICE_REPLY | `52` | placa | id, 1 = fazer, 0 = cancelar |
| TASK_OFFER | `14` | placa | igual ao OFFER; o conteúdo é um JSON `{"tool": …, "input": …}` de até 128 KB |
| TASK_DATA | `53` | PC | id (u32), número do conjunto (u8), tipo (u8: 0 texto, 1 JPEG), tamanho total (u32) e um bloco de até 1.024 bytes; `seq` é o número do bloco |
| TASK_ACK | `54` | placa | id e número do conjunto; `seq` é o próximo bloco que ela espera |

Etapas: 1 reconhecendo, 2 pensando, 3 pergunta, 4 executando, 5 feito, 6 falhou, 7 cancelado. O PC repete o estado a cada 0,5 s até a confirmação e depois a cada 2 s; a placa desiste depois de 12 s de silêncio. Um "fazer" ou "cancelar" é repetido até o estado mudar.

Um pedido da IA segue as mesmas etapas. O que não cabe num estado (a pergunta inteira, a resposta, a imagem da tela) vai antes dele em TASK_DATA, um bloco por vez, até 1 MB. O `HELLO` do programa leva um byte `01` no fim quando ele atende esses pedidos; com um T-Embed PC antigo a placa pede para atualizar.

## Testes

- `tests/pc/test_voice.py` (em `tests/host/run.sh`): o código da placa contra o programa real, com linha ruidosa, confirmação e cancelamento.
- `tests/pc/test_task.py` (também em `run.sh`): os pedidos da IA de ponta a ponta, com imagem de 300 KB, linha ruidosa, recusa e pedidos malformados.
- `tests/pc/test_pc.py`: frases, validação, pedido à API com a rede simulada.
- `.github/workflows/pc.yml`: num Windows real, instala pelo `Instalar.bat`, abre o Bloco de Notas e digita, abre o Chrome e o Edge num endereço local, reconhece uma fala em português, monta a janela e atende os pedidos da IA (copiar, colar, ler, capturar a tela, salvar).

No CI de 2026-12-30 a fala de teste levou de 1,5 a 3,5 s para virar texto.

Ainda sem teste: a placa física (modo USB, microfone) e uma chamada de verdade à API do Claude.
