# Integração da IA

## Limite de responsabilidade

O T-Embed AI não hospeda nem executa modelos de linguagem. Desde a versão 0.4.0 ele é um cliente HTTPS direto de dois provedores, escolhidos pelo usuário:

| Provedor | Endpoint | Autenticação |
| --- | --- | --- |
| Anthropic (Claude) | `POST https://api.anthropic.com/v1/messages` | header `x-api-key` + `anthropic-version: 2023-06-01` |
| Google (Gemini) | `POST https://generativelanguage.googleapis.com/v1beta/models/{modelo}:streamGenerateContent?alt=sse` | header `x-goog-api-key` |

As duas respostas chegam em streaming (Server-Sent Events) e são desenhadas na tela à medida que chegam. Sem chave configurada, o chat mostra "configure a chave" e nunca produz uma resposta simulada.

Fontes consultadas em 13/12/2026: documentação da Messages API da Anthropic (streaming, `output_config.effort`, `refusal`, fallbacks no servidor) e documentação da Gemini API (`streamGenerateContent`, `systemInstruction`, `inlineData`, `usageMetadata`).

## Arquitetura

```text
ChatApp / VoiceApp / AiSettingsApp        (tarefa da UI, núcleo 1)
        │  pedidos e leitura do texto parcial (mutex)
AiService                                 (tarefa FreeRTOS, núcleo 0, 16 KB de pilha)
        │  AiProvider: writeChat / headers / parseEvent / transcrição / modelos
ClaudeProvider · GeminiProvider
        │
HttpsClient (WiFiClientSecure + pacote de CAs embutido)
```

- `AiService` roda uma requisição por vez: chat, transcrição de áudio ou listagem de modelos. A UI consulta o estado (`Conectando`, `Aguardando`, `Recebendo`, `Concluído`, `Falhou`, `Cancelado`) e copia o texto parcial sob mutex.
- O corpo JSON é gerado duas vezes pelo mesmo código: uma passagem só conta bytes (`Content-Length`) e a outra escreve direto no socket. Anexos são lidos do MicroSD em blocos e codificados em base64 durante o envio; nenhum arquivo inteiro é carregado na RAM.
- A resposta é lida linha a linha (suporta `Transfer-Encoding: chunked`), com cancelamento e tempo limite de inatividade de 120 s no chat e 45 s nas demais operações.
- O texto e o JSON ficam na PSRAM (`PString`, `PVector` e um alocador do ArduinoJson próprio).

## Claude

Corpo enviado:

```json
{
  "model": "claude-opus-5-5",
  "max_tokens": 8192,
  "stream": true,
  "system": "…",
  "output_config": {"effort": "medium"},
  "fallbacks": "default",
  "messages": [ … ]
}
```

- **Modelos**: `claude-opus-5-5` (padrão), `claude-sonnet-5-5` e `claude-haiku-5-5`, ou qualquer ID da conta obtido em `GET /v1/models` ("Buscar modelos da conta") ou digitado.
- **Esforço** (`output_config.effort`): baixo, médio ou alto, enviado só para modelos que o aceitam (Opus/Sonnet/Haiku/Fable 5.x, Opus 4.5 a 4.8, Sonnet 4.6).
- **Raciocínio**: o parâmetro `thinking` não é enviado; nos modelos 5.x o raciocínio adaptativo já é o padrão. Blocos `thinking` e `redacted_thinking` da resposta são guardados como vieram e reenviados sem alteração nas próximas mensagens da mesma conversa. Quando a conversa fica grande, mensagens antigas saem pelo início do histórico, nunca do meio.
- **Recusa e fallback**: a opção "Fallback automático" envia `anthropic-beta: server-side-fallback-2026-07-01` com `"fallbacks": "default"` (somente em Opus 5.x, Fable 5.x e Sonnet 5.5). Se o modelo recusar (`stop_reason: "refusal"`), a resposta mostra o aviso e a categoria em `stop_details`. Se houver troca de modelo, o modelo que respondeu aparece no cabeçalho da mensagem.
- **Modo compatível**: se a API responder 400 citando blocos, beta, esforço ou fallback, o pedido é repetido uma vez só com texto no histórico, sem beta e sem esforço. Isso cobre modelos antigos e históricos de outro provedor.
- **Anexos**: imagens (`jpg`, `png`, `gif`, `webp`) como bloco `image`; PDF como bloco `document` em base64; arquivos de texto (`txt`, `md`, `csv`, `json`, código-fonte, `log`, `tex`…) como bloco `document` de texto com o nome do arquivo.
- Não são enviados `temperature`, `top_p`, `top_k` nem prefill de assistente.

## Gemini

Corpo enviado:

```json
{
  "systemInstruction": {"parts": [{"text": "…"}]},
  "contents": [{"role": "user", "parts": [{"text": "…"}, {"inlineData": {"mimeType": "image/png", "data": "…"}}]}],
  "generationConfig": {"maxOutputTokens": 8192}
}
```

- **Modelos**: `gemini-3.6-flash` (padrão), `gemini-3.8-flash` e `gemini-3.5-flash-lite`, ou a lista da conta (`GET /v1beta/models`, só modelos com `generateContent`).
- Partes com `thought: true` são ignoradas; o texto vem de `candidates[0].content.parts[].text`. `finishReason`, `promptFeedback.blockReason`, `usageMetadata` e `modelVersion` aparecem no cabeçalho ou no aviso da mensagem.
- **Anexos**: imagens, PDF e áudio (`wav`, `mp3`) como `inlineData`; arquivos de texto como parte de texto com o nome do arquivo.

## Funções do aparelho

No Chat, os dois provedores recebem a lista de funções da placa ([AGENT.md](AGENT.md)). Terminal e Editor não a recebem.

- **Claude**: `tools` com `eager_input_streaming` em cada função, mais `web_search_20250305` (até 4 pesquisas por resposta) quando "Pesquisar na web" está ligado. As funções só rodam com `stop_reason: "tool_use"`; os resultados vão todos juntos na mensagem seguinte, em blocos `tool_result`. Argumentos que não formam um JSON válido voltam como erro, sem rodar nada. `pause_turn` continua a resposta sem mensagem nova. Os blocos da resposta (raciocínio, chamadas, pesquisas e citações) são reenviados como vieram.
- **Gemini**: `functionDeclarations`, `functionCall` e `functionResponse`, com a `thoughtSignature` devolvida sem alteração. A pesquisa é uma função do aparelho (`pesquisar_na_web`) que faz outro pedido com `googleSearch`, porque nem todo modelo aceita a pesquisa junto com as funções.
- **Imagens** (tela do computador ou arquivo do MicroSD): no Claude, um bloco `image` dentro do `tool_result`; no Gemini, `parts` com `inlineData` dentro da `functionResponse`. Se o provedor recusar o pedido, a nova tentativa vai sem elas.
- **Modo compatível**: se o provedor recusar o pedido, a segunda tentativa vai sem a pesquisa e, no histórico, sem o raciocínio; as chamadas de função continuam.
- Sistema e lista de funções não mudam durante a conversa. Hora, bateria e memória, que mudam, vão na mensagem da pessoa, entre `<contexto>` e `</contexto>`.
- **Preço da pesquisa** (consultado em 31/12/2026): a Anthropic cobra US$ 10 por 1.000 pesquisas, mais os tokens. No Google, a pesquisa não está no plano gratuito da API; no pago, há 5.000 por mês sem custo e depois US$ 14 por 1.000.

## Voz

O microfone PDM (SPM1423, dados no GPIO42 e clock no GPIO39) grava em 16 kHz, 16 bits, mono, até 30 s, num buffer da PSRAM. Ao parar, o áudio é normalizado e enviado como WAV `inlineData` ao Gemini com o pedido "transcreva fielmente". O modelo usado é `gemini-3.5-flash-lite`; se a conta não o tiver (404), o pedido é repetido com o modelo de chat do Gemini. O texto transcrito volta para o campo de mensagem, e o usuário revisa antes de enviar. **A transcrição exige a chave do Google**, mesmo quando o chat usa o Claude.

## Bate-papo (Live API)

O app Bate-papo abre um WebSocket com `wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent`, com a chave no cabeçalho `x-goog-api-key` (conferido no SDK oficial `google-genai` 3.12.0 e no próprio servidor, que aceita a troca de protocolo e recusa uma chave inválida com o código 1007). O código fica em `src/voice/`.

1. **Setup**: modelo (`gemini-3.8-live`; se a conta não o tiver, `gemini-3.1-flash-live-preview`), resposta em `AUDIO`, voz, instrução de sistema, transcrição dos dois lados, `silenceDurationMs` de 700, `contextWindowCompression` e `sessionResumption`.
2. **Microfone**: PCM de 16 kHz em pedaços de 100 ms (`realtimeInput.audio`). Quem detecta o fim da fala é o servidor; "já falei" manda `audioStreamEnd`.
3. **Resposta**: PCM de 24 kHz em base64 dentro do JSON, lido em fluxo (`JsonStream`), sem nunca guardar a mensagem inteira, e posto numa fila de até 2 MB na PSRAM (43 s). Com a fila cheia, o firmware para de ler e o TCP segura o servidor.
4. **Vez de falar**: a placa não tem cancelamento de eco, então o microfone fica fechado enquanto o alto-falante toca. Para interromper, clique.
5. **Reconexão**: em `goAway`, ou se a conexão cair, abre outra com o último `newHandle`. Desiste depois de três tentativas seguidas sem nenhuma resposta no meio.

A Live API só existe para o Gemini: a API do Claude não recebe nem devolve áudio. Para ouvir o Claude, dite a pergunta no Chat.

- **Funções** (com "Agir no aparelho" ligado): `setup.tools` leva as mesmas `functionDeclarations` do Chat, sem `pesquisar_na_web`, e `googleSearch` quando "Pesquisar na web" está ligado. O servidor pede com `toolCall`, a placa responde com `toolResponse`, e o modelo só volta a falar depois disso (as chamadas são síncronas). Uma imagem vai antes do resultado, como um quadro em `realtimeInput.video`. `toolCallCancellation` ou uma conexão nova anulam o pedido. O fim anunciado da conexão (`goAway`) espera o resultado sair.
- Se o servidor recusar a sessão, a placa tenta de novo sem a pesquisa e depois sem as funções.

## Leitura em voz alta

`POST /v1beta/models/<modelo>:streamGenerateContent?alt=sse` com `responseModalities: ["AUDIO"]` e a voz escolhida. Modelos, em ordem: `gemini-3.8-flash-tts`, `gemini-3.8-flash-lite-tts`, `gemini-3.1-flash-tts-preview`; o próximo é tentado em 404, 429 (cota) e erros 5xx. Antes de enviar, o Markdown vira texto corrido, blocos de código viram "O código está na tela" e o texto é cortado em 1800 bytes, no fim de uma frase. A cota gratuita de TTS é pequena (usuários relatam 10 pedidos por dia por modelo); o Bate-papo não usa TTS.

## Chaves de API

- Nunca ficam no código-fonte, no MicroSD nem em logs. O `tools/check-project.mjs` falha o build se encontrar algo com formato de chave (`sk-ant-…`, `AIza…`) no repositório.
- São guardadas na NVS, namespace `tembed-keys` (`claude` e `gemini`). **A NVS não é criptografada**: quem tiver acesso físico à placa pode extrair as chaves da flash. Use chaves com limite de gasto e revogue-as se perder a placa.
- Formas de configurar:
  - Na placa: Configurações → Inteligência artificial → Chave da Anthropic / Chave do Google (teclado em modo senha). Segurar o item apaga a chave, com confirmação.
  - Pelo console USB a 115200 baud: `ai key claude "<chave>"` ou `ai key gemini "<chave>"`. A chave nunca é exibida de volta; `ai status` mostra só os 4 últimos caracteres.
  - Pelo painel **Configurar IA** do Web Flasher, que envia o mesmo comando pela USB.
- A memória do cabeçalho HTTP que contém a chave é apagada após cada requisição.

## TLS

O certificado do servidor é sempre validado. O firmware embute um pacote de 118 autoridades raiz (`data/cert/x509_crt_bundle.bin`, formato do ESP-IDF), gerado por `tools/gen_ca_bundle.py` a partir do `certifi` (lista da Mozilla) mais as raízes de `data/cert/extra_roots.pem`. Hoje a extra é a GlobalSign Root CA: a Mozilla a tirou em 2025, mas o Google ainda manda a GTS Root R1 e a R4 assinadas por ela no topo das cadeias, e a checagem do Arduino-ESP32 2.0.17 só procura o emissor do último certificado enviado. Cada raiz extra precisa ter o SHA-256 fixado no script. `tests/host/test_ca_bundle.cpp` confere que a busca do núcleo acha as raízes das APIs. Para atualizar:

```bash
pip install cryptography certifi
python tools/gen_ca_bundle.py            # Mozilla atual + extras
python tools/gen_ca_bundle.py --keep-bundle  # só junta as extras ao pacote atual
```

Se a conexão falhar, a tela mostra um motivo curto (`net/TlsError.h`) e o log serial mostra o texto do mbedTLS, o código e a memória interna livre.

## Histórico

Cada conversa é um arquivo JSONL em `/T-EMBED-AI/CHATS/<id>.jsonl` no MicroSD: uma linha de metadados e uma linha por mensagem (texto, anexos por caminho, provedor, modelo, tokens, avisos e os blocos brutos do Claude). A gravação é atômica (`.tmp` e depois renomeia). Sem MicroSD o chat funciona, mas a conversa não é salva.

## IA no editor

"Pedir alteração à IA" usa o mesmo `AiService` e o provedor e modelo escolhidos para o chat, numa requisição separada (não entra em nenhuma conversa salva):

- Limite: arquivos de até 64 KB, para caber com folga no limite de saída do modelo, já que a resposta traz o arquivo inteiro.
- Prompt de sistema próprio, em português, que pede o arquivo completo num único bloco cercado por crases, com a cerca mais longa que qualquer sequência de crases do arquivo, e até três linhas de notas depois do bloco.
- A mensagem do usuário leva o nome do arquivo, a linguagem detectada, o pedido e o conteúdo dentro de uma cerca maior que qualquer sequência de crases do arquivo.
- O firmware extrai o primeiro bloco cercado. Se a resposta foi cortada (limite de tokens) ou o bloco não fechou, a proposta é marcada como incompleta e não pode ser aplicada, só salva como arquivo novo para conferência.
- Nada é gravado automaticamente: o usuário vê as diferenças e escolhe aplicar no buffer (desfazível), salvar como novo arquivo, pedir outra alteração ou descartar.

"Analisar no chat" e "Enviar ao chat" abrem uma conversa comum com o arquivo como anexo (até 64 KB para texto e 4 MB para imagens e PDF), com as mesmas regras da seção de anexos.

## IA no terminal

O terminal mantém uma sessão própria (uma `Conversation` salva com as conversas, com título "Terminal · …") e usa o provedor e o modelo escolhidos para o chat, com outro prompt de sistema:

- Respostas curtas em português, adequadas à tela de 320x170.
- Código em blocos cercados com a linguagem e um nome de arquivo na linha de abertura (```` ```python ola.py ````), sempre com o arquivo completo.
- A IA é avisada de que não executa código, não acessa a internet, o MicroSD nem o computador e de que nunca deve dizer que executou, testou ou salvou algo. Para mexer em arquivos, ela sugere comandos do terminal, que o usuário digita.

Pedidos sobre arquivos:

| Comando | O que vai na requisição |
| --- | --- |
| `explain`, `review` | o arquivo como anexo (texto até 64 KB; imagens e PDF até 4 MB) e a instrução da tarefa |
| `fix`, `refactor`, `optimize` | o arquivo de texto como anexo; a instrução pede o arquivo completo num bloco com o mesmo nome |
| `log` | até 64 KB: o arquivo inteiro como anexo; acima disso, os últimos 32 KB no texto da mensagem |
| `organize` | só a lista de nomes da pasta (até 3 níveis e 160 itens), nunca o conteúdo dos arquivos |
| `change <n>` | o bloco n inteiro dentro da mensagem, com o pedido |

Uma observação digitada depois do caminho (`fix a.py faltou import`) é acrescentada ao pedido.

## Dados enviados

- Somente o texto confirmado pelo usuário, o histórico da conversa aberta e os anexos escolhidos explicitamente; no editor, o arquivo aberto, e só quando o usuário pede uma alteração; no terminal, o arquivo, o trecho de log ou a lista de nomes indicados no comando.
- Áudio somente depois de o usuário iniciar e parar a gravação. No Bate-papo, o microfone é transmitido continuamente ao Google do clique de começar até encerrar (menos enquanto a placa fala); o anel de LEDs fica aceso o tempo todo.
- Na leitura em voz alta, o texto da resposta vai ao Google, mesmo quando quem respondeu foi o Claude.
- Com "Agir no aparelho" ligado, o Chat e o Bate-papo também enviam, entre `<contexto>` e `</contexto>`, o nome configurado, a hora, o estado do aparelho e a memória, e o resultado de cada função que a IA usou. Isso inclui o texto dos arquivos que ela ler para atender ao pedido e os nomes das redes ao redor, se ela as procurar. Cada ação aparece na conversa. Desligue em Configurações → IA → "Agir no aparelho".
- Com o computador ligado à placa, a IA pode receber os títulos das janelas abertas, os nomes dos programas e o estado do sistema. A imagem da tela e o texto copiado só vão depois de um "Fazer" na placa, uma vez para cada pedido, e seguem no histórico da conversa a cada nova mensagem dela. As imagens do MicroSD que a IA abrir com `ler_arquivo` também são enviadas.
- Nada é enviado por causa da simples presença de um arquivo no MicroSD.
- O que é enviado fica sujeito às políticas de retenção do provedor escolhido.
