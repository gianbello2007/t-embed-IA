# Agente: a IA que age no aparelho

No Chat, o Claude e o Gemini recebem uma lista fechada de funções da placa. Quando um pedido pode ser atendido com uma delas, a IA a usa, lê o resultado e continua, até terminar ou chegar a 15 rodadas. Cada ação aparece na conversa. O modelo roda sempre no provedor; o que roda na placa são as funções.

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
| `listar_arquivos`, `ler_arquivo` | pastas (100 itens) e texto (8 KB por vez) do MicroSD | não |
| `escrever_arquivo` | cria um arquivo de texto de até 64 KB | só para mudar um que já existe |
| `apagar_arquivo` | apaga um arquivo | sempre |
| `rodar_codigo` | Python (MicroPython) ou JavaScript (QuickJS), até 5 min; devolve a saída | sempre, com o código para ler |
| `ler_nfc` | identificador e tipo de um cartão; não lê nem grava o conteúdo | não |
| `medir_radio` | nível de sinal em 315, 433, 868 ou 915 MHz por 2 s; só recepção | não |
| `procurar_wifi` | redes ao redor | não |
| `lembrar`, `esquecer` | memória entre conversas | não |
| pesquisa na web | no Claude, a do próprio provedor; no Gemini, `pesquisar_na_web` | não |

## Regras de segurança

- Quem decide o que precisa de confirmação é o firmware (`Toolbox`), não a IA. O pedido aparece na tela da placa; sem resposta em 2 minutos, nada é feito.
- `CONFIG`, `CHATS` e `TEMP`, dentro de `/T-EMBED-AI`, são inacessíveis para as funções de arquivo, e `LOGS` é só leitura. O caminho é resolvido antes dessa verificação (`..` não a contorna), e nomes curtos do FAT (`T-EMBE~1`) e nomes terminados em ponto ou espaço são recusados.
- Os programas rodam na mesma caixa de areia do app Scripts ([SCRIPTS.md](SCRIPTS.md)), sem rede.
- Chaves de API e senhas de Wi-Fi ficam na NVS e nenhuma função as lê.
- Não há função para transmitir rádio, enviar infravermelho ou digitar no computador.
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

Configurações → IA → "Agir no aparelho" desliga todas as funções e o contexto. "Pesquisar na web" desliga só a pesquisa.

## Acrescentar uma função

1. Um valor em `ToolId` e uma entrada em `kSpecs` (`include/agent/ToolSpecs.h`, `src/agent/ToolSpecs.cpp`). O esquema vai igual para os dois provedores.
2. O texto que aparece na conversa, em `describeCall`.
3. A execução em `Toolbox::start` (e em `tick`, se demorar). Se ela muda ou apaga algo que a pessoa fez, passa por `ask`.
4. Os testes em `tests/host/test_agent.cpp` e a tela em `tests/sim/main.cpp`.
