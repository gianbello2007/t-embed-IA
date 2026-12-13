# Changelog

## 0.5.0 — 2026-12-13

### Adicionado

- **Arquivos** (app no Início): navegação pelo MicroSD com pasta atual, espaço livre, ícones por tipo e ordenação por nome, tamanho ou data. Folha de ações por item: abrir, abrir no editor, enviar ao chat, renomear, copiar, recortar, duplicar, apagar (com confirmação) e propriedades (pastas mostram tamanho total e número de itens). Na pasta: colar ou mover para cá, nova pasta, novo arquivo, buscar por nome, ir para os locais do T-Embed AI e espaço do cartão.
- Operações longas (copiar, mover entre pastas, apagar pastas, medir e buscar) rodam em fatias de 25 ms com cartão de progresso; o botão de usuário cancela. A cópia confere o espaço livre antes de começar. As pastas do sistema (`/T-EMBED-AI/...`) não podem ser renomeadas, movidas nem apagadas.
- **Editor** (app no Início): novo documento Markdown, novo script Python ou JavaScript, novo `.txt`, abrir arquivo e recentes. Arquivos de até 8 MB e 200 mil linhas, lidos por demanda do MicroSD (só as linhas editadas ficam na memória). Preserva BOM, terminação CRLF ou LF e a quebra final; recusa arquivos binários.
- Destaque de sintaxe para Python, JavaScript, C/C++, JSON, Markdown, HTML/XML e INI, com numeração de linhas e linha atual em várias linhas quando é longa.
- Edição pelo encoder: girar move o cursor com aceleração, clicar edita a linha no teclado virtual (o texto com quebras vira várias linhas), segurar abre o menu. Menu com inserir, duplicar, copiar, recortar, colar e apagar linhas; desfazer (64 passos); ir para linha; buscar e buscar próxima; substituir na linha ou no arquivo; salvar; salvar como; informações.
- Salvamento atômico com diário: o arquivo é escrito em `.tmp` e trocado pelo original com um registro em `/T-EMBED-AI/CONFIG/commit.journal`. Se a energia cair no meio da troca, o boot conclui a operação. O boot também recupera conversas `.tmp` órfãs e limpa `/T-EMBED-AI/TEMP`.
- **IA no editor**: "Pedir alteração à IA" envia o arquivo (até 64 KB) e o pedido ao provedor escolhido. A resposta vira uma revisão com as diferenças linha a linha (removidas em vermelho, adicionadas em verde) e as notas da IA. Opções: aplicar no editor (uma etapa que pode ser desfeita, sem salvar sozinho), salvar como novo arquivo (`nome-ia.ext`), pedir outra alteração ou descartar. Respostas cortadas não podem ser aplicadas.
- "Analisar no chat" (editor) e "Enviar ao chat" (arquivos) abrem uma conversa nova com o arquivo anexado.
- Chat: "Renomear conversa" no menu; aviso "Resposta do chat pronta" quando a resposta termina com outro app na tela.
- Testes de lógica no computador (`tests/host/`, com AddressSanitizer e UBSan): buffer de texto, desfazer, busca, substituição, salvamento, diff e destaque de sintaxe, além do conversor de TeX. Rodam no CI antes da compilação.

### Alterado

- O Início passou a ter Chat, Arquivos, Editor, Sistema e Configurações.
- O seletor de arquivos ganhou o modo de escolha de pasta.
- As respostas do chat são processadas a cada volta do laço principal, mesmo com outro app aberto.

### Conhecidas / pendentes

- Nada desta versão foi validado na placa física ainda; a compilação no CI não prova o funcionamento.
- O editor edita uma linha por vez no teclado virtual (até 4000 bytes por edição); não há seleção de várias linhas.
- A IA no editor aceita arquivos de até 64 KB e devolve o arquivo inteiro, o que gasta tokens proporcionais ao tamanho.
- Mover entre pastas é instantâneo (renomear no cartão); copiar arquivos grandes leva tempo proporcional ao tamanho.

## 0.4.0 — 2026-12-13

### Adicionado

- **Chat com IA** (app Chat no Início) com dois provedores: **Claude** (Anthropic Messages API) e **Gemini** (Google Gemini API). Respostas em streaming desenhadas enquanto chegam, com indicador animado, rolagem que acompanha o texto e cabeçalho com modelo e tokens.
- Respostas formatadas: títulos, listas, citações, blocos de código, tabelas, **negrito**, `código` e matemática em TeX convertida para Unicode (frações, potências, índices, raízes, letras gregas, ℝ, ∑, ∫).
- Conversas salvas no MicroSD em `/T-EMBED-AI/CHATS/*.jsonl`, com lista, retomada e exclusão (toque longo). A resposta continua chegando se você sair da conversa.
- **Anexos** do MicroSD (até 4 por mensagem): imagens e PDF até 4 MB, arquivos de texto e código até 64 KB; áudio WAV/MP3 no Gemini. Os arquivos são lidos e codificados em blocos durante o envio.
- **Ditado**: gravação pelo microfone PDM (até 30 s) e transcrição pelo Gemini; o texto volta para o campo de mensagem para revisão.
- **Configurações → Inteligência artificial**: provedor, chaves de API (teclado em modo senha), modelo de cada provedor (predefinidos, lista da conta ou ID digitado), esforço do Claude, limite de tokens, estilo das respostas, fallback em recusas e teste da chave.
- Claude: `output_config.effort`, fallback no servidor em recusas (`server-side-fallback-2026-07-01`), aviso de recusa com a categoria, blocos de raciocínio preservados no histórico e repetição automática em modo compatível quando o modelo não aceita esses campos.
- Console USB: `ai status`, `ai provider`, `ai model`, `ai key` e `ai forget`. A chave nunca é exibida.
- Web Flasher: painel **Configurar IA**, que envia a chave e o provedor pela USB.
- `HttpsClient` com validação TLS por um pacote de 117 autoridades raiz embutido (`data/cert/x509_crt_bundle.bin`, gerado por `tools/gen_ca_bundle.py`).
- Fonte `FontBold` (Inter SemiBold) e caracteres de desenho de caixa na fonte mono.
- `tools/check-project.mjs` verifica o pacote de CAs e falha se encontrar algo com formato de chave de API no repositório.

### Alterado

- O Início ganhou o app Chat como primeiro item.
- `docs/API_INTEGRATION.md` deixou de ser um contrato planejado e descreve a integração real.

### Conhecidas / pendentes

- Nada desta versão foi validado na placa física ainda; a compilação no CI não prova o funcionamento.
- As chaves ficam na NVS sem criptografia. Use chaves com limite de gasto.
- A transcrição de voz exige a chave do Google, mesmo com o chat no Claude.
- Uma conversa muito longa tem as mensagens mais antigas retiradas do envio (continuam salvas no MicroSD).

## 0.3.0 — 2026-12-13

### Adicionado

- **AppManager**: pilha de apps com transições deslizantes, barra de status (título, relógio, MicroSD, Wi-Fi e bateria), toasts animados e escurecimento da tela por inatividade.
- **Identidade visual**: tema escuro com destaque coral, quadro inteiro em sprite na PSRAM, fontes suaves geradas (Inter e DejaVu, ver `docs/FONTS.md`) com acentos e símbolos matemáticos, 24 ícones vetoriais desenhados com antisserrilhamento, animações com easing.
- **Início**: animação de abertura, relógio grande, data, status de Wi-Fi e MicroSD e carrossel de apps.
- **Teclado virtual** com categorias `abc`, `àé`, `123`, `</>`, `∑` e `TeX`, Shift, cursor, aceleração do encoder e modo senha.
- **Configurações**: Wi-Fi (buscar, conectar digitando a senha na própria placa, redes salvas, esquecer), tela (brilho, tempo para escurecer, inversão de cores, troca vermelho/azul), entrada (sentido e sensibilidade do encoder), fuso horário, LEDs e "Sobre". Tudo salvo na NVS (`tembed-cfg`).
- **Relógio** sincronizado por NTP quando há Wi-Fi.
- **Sistema**: versão, memória livre (interna e PSRAM), tempo ligado, MicroSD, bateria, Wi-Fi e endereços I2C.
- Encoder decodificado por interrupção com tabela de quadratura; botões com clique ao soltar e toque longo disparado aos 600 ms.
- LEDs com animação de atividade.

### Alterado

- A tela única da Fase 1 (`HomeScreen`) foi substituída pelos apps acima.
- Versão do firmware definida em `platformio.ini` (`T_EMBED_AI_VERSION`) e exibida em "Sobre".

### Conhecidas / pendentes

- Nada desta versão foi validado na placa física ainda. Se as cores aparecerem trocadas, use Configurações → Tela → "Trocar vermelho e azul"; se aparecerem invertidas, "Inverter cores".
- A NVS continua sem criptografia.

## 0.2.1 — 2026-12-12

### Corrigido

- Tela sem imagem no primeiro teste na placa (v0.2.0). O display passa a usar a porta **HSPI**, como na configuração oficial da LilyGo para esta placa (`Setup214_LilyGo_T_Embed_PN532.h`); no ESP32-S3 com `espressif32` 6.x, a porta FSPI padrão do TFT_eSPI deixa o ST7789 em branco.
- O MicroSD agora usa o mesmo `SPIClass` do display. Antes, display e SD ficavam em controladores SPI diferentes sobre os mesmos pinos, e o último a iniciar "roubava" os pinos do outro.
- Backlight AW9364: sequência corrigida (a primeira borda de subida acende no máximo; cada pulso extra reduz um nível). O brilho inicial é o máximo, 16/16.
- USB no modo "CDC and JTAG" (`ARDUINO_USB_MODE=1`), igual ao recomendado pela LilyGo: o console e a gravação usam a mesma porta USB.

### Adicionado

- Texto "T-Embed AI" logo após iniciar o display, antes do restante do boot.
- Web Flasher: botão **Reiniciar placa e ver log**, que reinicia a placa pela porta USB e mostra o log de inicialização.

## 0.2.0 — 2026-12-12

### Adicionado

- `WiFiService`: até 5 redes conhecidas na NVS (namespace `tembed-wifi`), busca assíncrona, conexão à rede conhecida mais forte, reconexão automática com espera crescente (5 s a 60 s) e desligamento manual. O driver não guarda cópia própria das credenciais (`WiFi.persistent(false)`).
- `Battery`: telemetria somente leitura do BQ27220 (percentual, tensão, corrente, temperatura, capacidade, saúde, autonomia) e do status do BQ25896 (carga e USB). Nenhum registro é escrito.
- `SerialConsole`: console USB a 115200 baud com `help`, `status`, `battery` e `wifi list|scan|add|forget|connect|disconnect`. A senha nunca é exibida e o buffer é apagado após cada comando.
- Telas **Rede** (status, IP, sinal e lista de redes com rolagem) e **Bateria**; indicador de bateria no cabeçalho.
- Quadro inteiro desenhado em um sprite na PSRAM e enviado de uma vez: as atualizações periódicas não piscam mais.
- Web Flasher: painel **Configurar Wi-Fi**, que envia a rede pela porta USB para o firmware em execução, busca redes e mostra o status.
- Workflow: compila também em pull requests; o GitHub Pages só é publicado a partir de `main`.

### Conhecidas / pendentes

- A NVS não está criptografada: a senha do Wi-Fi pode ser extraída por quem tiver acesso físico à flash. Criptografia de flash/NVS fica para a fase de segurança.
- A entrada de senha pelo teclado virtual na própria placa chega com a Fase 2.
- O deploy do Web Flasher falhava porque o GitHub Pages não estava ativado no repositório (Settings → Pages → Source: GitHub Actions).
- Nenhum item desta versão foi validado na placa física ainda.

## 0.1.0 — 2026-11-25

### Adicionado

- Auditoria de hardware, matriz de viabilidade e plano de validação para a T-Embed CC1101 Plus.
- Projeto PlatformIO fixado em `espressif32@6.13.0`, Arduino e perfil ESP32-S3 com 16 MB de flash e OPI PSRAM.
- Particionamento OTA de duas imagens de 7 MB e armazenamento local de 2 MB; dados de usuário permanecem no MicroSD.
- Mapa de pinos centralizado, inicialização segura dos CS SPI e controle centralizado da alimentação compartilhada GPIO15.
- Tela inicial escura em 320 x 170, navegação por encoder/botões, serviço de LEDs e painel de diagnóstico.
- Montagem do MicroSD e criação da árvore `/T-EMBED-AI`.
- Sondagem I2C de PN532, BQ27220 e BQ25896, sem alteração dos registros de carga.
- Web Flasher estático com Web Serial, validação ESP32-S3, manifesto de release com SHA-256 e seleção manual de binários.
- Workflow GitHub Actions para compilar o ESP32-S3, montar o pacote do Web Flasher, publicar artefatos e implantar no GitHub Pages.

### Conhecidas / pendentes

- Nenhuma compilação foi executada neste ponto sem PlatformIO Core instalado no ambiente de desenvolvimento. A tentativa de instalar um toolchain isolado foi bloqueada pela credencial TLS do ambiente (`curl: SEC_E_NO_CREDENTIALS`); nenhuma instalação global foi feita.
- A presença do nRF24L01 não é assumida: fontes oficiais recentes o descrevem como módulo externo opcional.
- Leituras do BQ27220, configuração segura do BQ25896, Wi-Fi provisionado, IA, áudio, USB e rádio são fases posteriores.
