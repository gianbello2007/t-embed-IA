# Agente: a IA que age no aparelho e no computador

No Chat (Claude ou Gemini) e no Bate-papo falado (Gemini), a IA recebe uma lista fechada de funções da placa e do computador ligado a ela. Quando um pedido pode ser atendido com uma delas, a IA a usa, lê o resultado e continua, até terminar ou chegar a 15 rodadas. Cada ação aparece na conversa. O modelo roda sempre no provedor; o que roda na placa e no computador são as funções.

![Agente no Chat: ações, confirmação, cartão NFC e lembrete](images/agente.png)

Exemplos: "acenda os LEDs de azul", "me avise em 10 minutos para tirar o bolo", "calcule em Python quanto rende 500 por mês a 0,8%", "resuma o arquivo notas.md e salve em DOCUMENTS", "que cartão é este?", "lembre que eu estudo à noite", "vai chover amanhã?".

## Funções

| Função | O que faz | Confirmação |
| --- | --- | --- |
| `estado_do_aparelho` | data, bateria, Wi-Fi, espaço, brilho, volume, lembretes, ligação com o computador | não |
| `leds` | anel de LEDs: fixo, piscar, respirar, girar, arco-íris, normal | não |
| `tocar_som` | sinal pronto ou melodia de até 20 s | não |
| `ajustar_aparelho` | brilho da tela, volume, brilho dos LEDs | não |
| `abrir_app` | abre um app depois que a resposta termina | não |
| `criar_lembrete`, `listar_lembretes`, `apagar_lembrete` | timers, alarmes e lembretes (até 20) | não |
| `listar_arquivos`, `ler_arquivo` | pastas (100 itens), texto (8 KB por vez) e imagens (até 3,5 MB) do MicroSD | não |
| `escrever_arquivo` | cria um arquivo de texto de até 64 KB | só para mudar um que já existe |
| `apagar_arquivo` | apaga um arquivo | sempre |
| `rodar_codigo` | Python (MicroPython) ou JavaScript (QuickJS), até 5 min; devolve a saída | sempre, com o código para ler |
| `ler_nfc` | identificador e tipo de um cartão; não lê nem grava o conteúdo | não |
| `medir_radio` | nível de sinal em 315, 433, 868 ou 915 MHz por 2 s; só recepção | não |
| `procurar_wifi` | redes ao redor | não |
| `lembrar`, `esquecer` | memória entre conversas | não |
| pesquisa na web | no Claude, a do próprio provedor; no Gemini, `pesquisar_na_web` | não |

## Funções do computador

Precisam do cabo USB e do programa T-Embed PC aberto num Windows 10 ou 11 ([PC_VOICE.md](PC_VOICE.md)). Se o modo USB estiver desligado, a placa pergunta antes de ligá-lo, porque o console e o Web Flasher só voltam depois de reiniciar.

![Agente no computador: ligar, agir, ver a tela e responder](images/agente-pc.png)

Exemplos: "abra o Chrome e pesquise receita de pão", "que erro é este na minha tela?", "resuma o texto que eu copiei", "escreva um e-mail pedindo prazo e cole aqui", "faça uma planilha com esses gastos e salve no computador", "quanto espaço livre tem no computador?".

| Função | O que faz | Confirmação |
| --- | --- | --- |
| `agir_no_computador` | até 8 ações em ordem: abrir programa, site ou pasta, pesquisar, digitar, atalhos, música, volume, energia | desligar, reiniciar, suspender, fechar janela, Enter, colar e endereços com parâmetros ou longos |
| `ver_tela_do_computador` | manda à IA uma imagem da tela principal | sempre |
| `consultar_computador` | janelas abertas, programas instalados, estado do sistema | não |
| `consultar_computador` com `texto_copiado` | lê o último texto copiado (Ctrl+C) | sempre |
| `escrever_no_computador` | deixa um texto pronto para colar, ou salva um arquivo novo em `Documentos\T-Embed AI` | não |
| `escrever_no_computador` com `colar` | cola um texto na janela da frente | sempre, com o texto inteiro para ler |

- Quem decide o que precisa de confirmação aqui é o T-Embed PC (`pc/tembed_pc/tasks.py`), que confere cada campo do pedido. A pergunta aparece na placa.
- A IA não roda comandos, não lê, não altera nem apaga arquivos do computador. Os que ela salva são sempre novos, com extensão de texto.
- Um texto que o gerenciador de senhas marcou como secreto não é lido, mesmo com a confirmação.
- A IA não clica. Ela vê a tela, mas age pelas ações da lista.
- A imagem da tela fica com a conversa no MicroSD (`/T-EMBED-AI/CHATS/IMAGENS`) e é apagada junto com ela.

## Por voz

No Bate-papo valem as mesmas funções e as mesmas confirmações: "acenda os LEDs de azul", "me lembre de beber água em uma hora", "abra o YouTube no computador", "que erro é este na minha tela?".

- O Gemini fica em silêncio e o microfone fechado enquanto uma função roda. A tela mostra o que está sendo feito, e o botão de usuário cancela só a ação; a conversa continua.
- A confirmação é na tela da placa, com o encoder. Dizer "sim" em voz alta não confirma nada.
- "Abra o terminal" encerra a conversa depois da resposta e abre o app.
- As ações ficam na transcrição guardada no Chat.
- A pesquisa na web é a do próprio Gemini. Se a conta não a tiver, ou se o modelo recusar as funções, a conversa segue sem elas.

![Bate-papo com ações: confirmar, ler um cartão e pensar](images/agente-voz.png)

## Regras de segurança

- Quem decide o que precisa de confirmação é o firmware (`Toolbox`) ou, no computador, o T-Embed PC, nunca a IA. O pedido aparece na tela da placa; sem resposta em 2 minutos, nada é feito.
- `CONFIG`, `CHATS` e `TEMP`, dentro de `/T-EMBED-AI`, são inacessíveis para as funções de arquivo, e `LOGS` é só leitura. O caminho é resolvido antes dessa verificação (`..` não a contorna), e nomes curtos do FAT (`T-EMBE~1`) e nomes terminados em ponto ou espaço são recusados.
- Os programas rodam na mesma caixa de areia do app Scripts ([SCRIPTS.md](SCRIPTS.md)), sem rede.
- Chaves de API e senhas de Wi-Fi ficam na NVS e nenhuma função as lê.
- Não há função para transmitir rádio nem para enviar infravermelho.
- Argumentos inválidos ou cortados voltam como erro, sem executar nada.
- O texto de arquivos, páginas, cartões e programas é informação, não ordem, e o prompt diz isso à IA. Isso reduz o risco de um arquivo ou uma página conter instruções maliciosas, mas não o elimina: leia o que a tela de confirmação mostra antes de aceitar. Listar e ler arquivos não pede confirmação, então não peça à IA para abrir pastas com documentos que você não quer enviar ao provedor.

## Memória e contexto

- A memória é um arquivo de texto, `/T-EMBED-AI/CONFIG/memoria.txt`: um fato por linha, até 300 bytes cada e 4 KB no total. Dá para ler e editar em Arquivos.
- A primeira mensagem de uma conversa leva, entre `<contexto>` e `</contexto>`, a hora, a bateria, o nome configurado e a memória. As outras levam só a hora, quando ela mudou bastante. Um fato guardado vale para as conversas novas.
- O contexto e o resultado das funções vão para o provedor escolhido. Veja "Dados enviados" em [API_INTEGRATION.md](API_INTEGRATION.md).

## Lembretes

Ficam na NVS e continuam depois de desligar a placa. A hora precisa estar certa (Wi-Fi, pelo menos uma vez depois de ligar). No horário, o alarme abre sobre qualquer app, acende a tela, toca e pisca os LEDs por até 1 minuto. "Mais 5 min" adia. Com a placa desligada nada toca; o lembrete vencido aparece quando ela liga e acerta a hora.

## Pesquisa na web

É cobrada pelo provedor, à parte dos tokens (preços consultados em 31/12/2026): US$ 10 por 1.000 pesquisas no Claude, com no máximo 4 por resposta. No Gemini, a pesquisa não está no plano gratuito da API; no pago, há 5.000 por mês sem custo e depois US$ 14 por 1.000. Se a conta não tiver a pesquisa, o Chat continua sem ela.

## Desligar

Configurações → IA → "Agir no aparelho" desliga todas as funções e o contexto, no Chat e no Bate-papo. "Pesquisar na web" desliga só a pesquisa.

## Acrescentar uma função

1. Um valor em `ToolId` e uma entrada em `kSpecs` (`include/agent/ToolSpecs.h`, `src/agent/ToolSpecs.cpp`). O esquema vai igual para os dois provedores.
2. O texto que aparece na conversa, em `describeCall`.
3. A execução em `Toolbox::start` (e em `tick`, se demorar). Se ela muda ou apaga algo que a pessoa fez, passa por `ask`.
4. Os testes em `tests/host/test_agent.cpp` e a tela em `tests/sim/main.cpp`.

Uma ação nova no computador entra em `pc/tembed_pc/actions.py` ou `tasks.py`, com o teste em `tests/pc/test_task.py`; `tests/host/test_agent.py` confere se os dois lados combinam.
