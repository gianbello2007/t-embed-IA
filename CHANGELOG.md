# Changelog

## 1.1.0-rc.10 — 2026-12-31

A placa ganha um aplicativo para Android. Testado no simulador e em um Android emulado; o Bluetooth ainda não foi testado na placa.

### Adicionado

- **App Celular e aplicativo T-Embed para Android.** Por Bluetooth, com código na tela para parear uma vez. O celular mostra a tela da placa ao vivo, gira o encoder e aperta os botões, digita nos campos de texto e cuida dos arquivos do MicroSD: enviar, baixar, criar pasta, mudar o nome e apagar.
- Arquivos maiores vão pelo Wi-Fi local, cifrados, quando os dois estão na mesma rede. Se a conexão cair, continuam de onde pararam.
- "Compartilhar" de qualquer app do celular guarda o arquivo no MicroSD.
- A IA abre o app Celular quando pedem.
- O APK fica na página do Web Flasher.

### Corrigido

- **O `Instalar.bat` parava em "Copiando o programa"** quando aberto no .zip do repositório (pasta `pc`), que não tem a pasta `app`. Agora instala dali também e, se faltarem arquivos, diz o que baixar. A cópia já instalada só sai depois que a nova está completa.
- Acentos do instalador no .zip do repositório. O CI instala também com o Python 3.14.

### Alterado

- Versão 1.1.0-rc.10. O Bluetooth vem desligado, porque ocupa memória interna.

## 1.1.0-rc.9 — 2026-12-31

### Corrigido

- **O Bate-papo pausava assim que começava a ouvir**, dizendo que ninguém falou por um minuto e meio. Ligar o microfone leva alguns milissegundos, e a conta do silêncio, feita com a hora lida antes disso, dava um número enorme. Agora ele espera os 90 segundos de verdade. No simulador, o microfone passou a levar tempo para ligar, como na placa, o que repete o defeito; e há testes para a espera e para a pausa.

### Alterado

- Versão 1.1.0-rc.9.

## 1.1.0-rc.8 — 2026-12-31

O agente ganha voz: no Bate-papo, é só pedir e o Gemini faz, na placa e no computador. Testado no simulador e contra um servidor WebSocket de teste; ainda não na placa nem com uma chave real.

### Adicionado

- **Bate-papo com ações.** As mesmas funções do Chat, com as mesmas confirmações na tela: LEDs, sons, lembretes, arquivos, programas, NFC, memória e o computador, inclusive ver a tela dele. O botão cancela só a ação, e a conversa continua.
- O Bate-papo conhece a memória do aparelho e pesquisa na web, quando a conta do Gemini permite.
- As ações feitas por voz ficam na conversa guardada no Chat.
- Testes: chamadas, cancelamento, imagem e troca de conexão em `test_voice_live.cpp` e `test_live.py`; conversa com ações no simulador.

### Alterado

- Se o Gemini recusar a sessão, a placa tenta de novo sem a pesquisa e depois sem as funções, em vez de encerrar.
- Com "Agir no aparelho" ligado, o Bate-papo envia ao Google o mesmo contexto e os mesmos resultados que o Chat.
- Versão 1.1.0-rc.8.

## 1.1.0-rc.7 — 2026-12-31

O agente chega ao computador: pelo cabo USB, a IA do Chat vê a tela, usa programas e entrega textos no Windows. Testado no simulador e, no CI, num Windows real; ainda não na placa nem com chaves reais. **Exige atualizar o T-Embed PC** (baixe o `t-embed-pc.zip` de novo e abra o `Instalar.bat`).

### Adicionado

- **Agir no computador.** No Chat, o Claude e o Gemini abrem programas, sites e pastas, pesquisam, digitam, usam atalhos e controlam música, volume e energia, até 8 ações por pedido.
- **Ver a tela.** "Que erro é este?": a IA recebe uma imagem da tela do computador, depois de um "Fazer" na placa.
- **Ler e escrever.** Ela lê o último texto copiado (com confirmação), deixa um texto pronto para colar, cola na janela da frente (com o texto inteiro para ler antes) ou salva um arquivo de texto novo em `Documentos\T-Embed AI`. Também consulta janelas abertas, programas e estado do sistema.
- A IA abre imagens do MicroSD com `ler_arquivo`.
- Se o modo USB estiver desligado, a placa pergunta e liga; se o programa estiver fechado, ela espera.
- Testes: `tests/pc/test_task.py` (placa e programa de ponta a ponta, com linha ruidosa), pedidos com imagem aos dois provedores, os pedidos da IA num Windows real e as telas novas no simulador.

### Segurança

- O T-Embed PC confere cada pedido contra uma lista fechada e decide o que precisa de confirmação: ver a tela, ler o texto copiado, colar, Enter, fechar janela, desligar e abrir endereços com parâmetros ou longos. A IA não roda comandos nem lê, altera ou apaga arquivos do computador.
- Textos que o gerenciador de senhas marcou como secretos não são lidos.

### Alterado

- O texto do rodapé do Chat não passa mais por baixo de "botão cancelar".
- T-Embed PC 1.1.0, que agora instala o Pillow (imagem da tela).
- Versão 1.1.0-rc.7.

## 1.1.0-rc.6 — 2026-12-31

O T-Embed vira um agente: no Chat, o Claude e o Gemini deixam de só responder e passam a agir na placa. Testado no simulador e nos testes; ainda não na placa nem com chaves reais.

### Adicionado

- **Funções do aparelho no Chat.** A IA acende os LEDs com efeitos, toca sinais e melodias, muda brilho e volume, abre apps, cria timers e lembretes, lista, lê, grava e apaga arquivos do MicroSD, escreve e roda programas em Python e JavaScript, identifica cartões NFC, mede o nível de rádio (só recepção), procura redes Wi-Fi e consulta bateria, espaço e hora. Ela encadeia até 15 rodadas de ações em um pedido, e cada ação aparece na conversa. Lista completa em `docs/AGENT.md`.
- **Confirmação na placa** para rodar código (com o código para ler antes), mudar um arquivo que já existe e apagar. Sem resposta em 2 minutos, nada é feito.
- **Lembretes.** App novo no Início e alarme que abre sozinho na hora, com som, LEDs e "Mais 5 min", mesmo com a tela desligada. Ficam guardados ao desligar a placa.
- **Memória.** "Lembre que…" guarda um fato no MicroSD (`CONFIG/memoria.txt`), que passa a valer nas próximas conversas; "esqueça…" apaga.
- **Pesquisa na web** com fontes, no Claude e no Gemini. É cobrada pelo provedor: US$ 10 por 1.000 pesquisas no Claude; no Gemini, exige o plano pago da API.
- Configurações → IA: "Agir no aparelho" e "Pesquisar na web", ligados de fábrica.
- Testes: `tests/host/test_agent.cpp` e `test_agent.py` (argumentos, funções, melodias, lembretes, memória, pastas permitidas), `tests/host/providers.sh` (pedidos e respostas em fluxo dos dois provedores, no CI) e as telas novas no simulador.

### Alterado

- Com "Agir no aparelho" ligado, o Chat envia ao provedor o nome configurado, a hora, o estado do aparelho, a memória e o resultado de cada função usada.
- Uma linha da resposta em fluxo pode ter até 1 MB, por causa dos resultados de pesquisa.
- Versão 1.1.0-rc.6.

## 1.1.0-rc.5 — 2026-12-31

Conversar por voz: o aplicativo "Bate-papo" ouve, responde em voz alta e volta a ouvir, e o Chat lê em voz alta a resposta do que foi ditado. Testado no simulador e contra um servidor WebSocket de teste; ainda não na placa nem com uma chave real.

### Adicionado

- **Bate-papo.** Aplicativo novo no Início, ao lado do Chat. Um clique começa, e daí em diante é só falar: o Gemini percebe quando a pessoa termina e responde pelo alto-falante, com a legenda acompanhando a voz. Clique durante a resposta interrompe; clique durante a fala avisa "já falei"; girar muda o volume; o botão encerra. Oito vozes, escolhidas girando antes de começar.
- A conversa falada é transcrita e fica guardada no Chat, onde dá para continuar por texto com o Claude ou o Gemini.
- Usa a Live API do Gemini (`gemini-3.8-live`, reserva `gemini-3.1-flash-live-preview`) por WebSocket. Passa sozinha para uma conexão nova quando o Google encerra a atual (cerca de 10 minutos) ou quando o Wi-Fi cai por instantes, sem perder o assunto, e pausa depois de 90 s sem ninguém falar, para não gastar cota à toa.
- **Chat: resposta falada.** Quando a pergunta foi ditada, a resposta (do Claude ou do Gemini) é lida em voz alta. O menu ganhou "Ouvir a resposta". Vozes do Gemini TTS, com três modelos tentados em ordem porque cada um tem a sua cota diária. Em Configurações → IA: "Voz da IA" e "Ler resposta do ditado".
- Testes: `tests/host/test_voice_live.cpp` (fila de som, base64, JSON em fluxo, quadros WebSocket, ganho do microfone, sessão inteira com servidor roteirizado), `tests/host/test_live.py` (o mesmo código contra a biblioteca `websockets`, com ThreadSanitizer) e as telas do Bate-papo no simulador.

### Alterado

- `Speaker` toca som que ainda está chegando e `Microphone` ouve sem limite de tempo, com ganho automático. Ditado, Voz no PC e Hardware Lab continuam iguais.
- `HttpsClient` abre WebSocket; as requisições comuns não mudaram.
- Versão 1.1.0-rc.5.

## 1.1.0-rc.4 — 2026-12-31

Escrever com o encoder ficou cerca de cinco vezes mais curto: o teclado prevê a próxima letra e completa palavras em português. Conferido no simulador e nos testes; ainda não na placa.

### Adicionado

- **Teclado com previsão** para mensagens, perguntas, nomes e buscas. Depois de cada letra, as mais prováveis ficam ao lado do ponto de partida; girar para a esquerda chega às palavras inteiras. Entre palavras, as 14 iniciais mais comuns aparecem sempre no mesmo lugar. Em 12 frases de teste, de 9,9 para 1,9 passos do encoder por letra e de 1,0 para 0,7 clique, para quem gira sempre pelo lado mais curto (`tests/host/test_keyboard.cpp`).
- **Acentos, espaços e maiúsculas automáticos** nas frases: "voce" vira "você" no espaço, a palavra aceita já vem com espaço e a pontuação encosta nela. O botão de usuário desfaz a palavra ou o acento.
- O campo de texto mostra duas linhas.
- **Menu do teclado** (segurar o encoder): enviar, acentos e símbolos, maiúsculas, nova linha, mover o cursor girando, apagar a palavra e o jeito de escrever.
- Configurações → Encoder e botões → "Jeito de escrever": previsão ou grade.
- Lista de 24 mil palavras do português na flash (`data/words/pt.bin`, 247 KB), gerada do wordfreq por `tools/gen_words.py`, sob CC BY-SA 4.0. Funciona sem internet, e nada do que se escreve é guardado ou enviado para prever.

### Alterado

- **Senhas, comandos e código** usam uma grade em dois passos: escolha a linha, clique, escolha a tecla, clique. Os números têm uma linha própria, junto das letras.
- Segurar o encoder no teclado abre o menu; antes trocava de categoria. As categorias ficam na primeira linha da grade.
- Versão 1.1.0-rc.4.

### Corrigido

- **Cliques perdidos ao escrever rápido.** Todo aperto até 150 ms depois de um passo era tratado como empurrão e ignorado. Agora só até 80 ms (os empurrões medidos vêm de 30 a 45 ms depois do passo); de 80 a 150 ms vale como clique, desde que o encoder não gire mais antes de soltar.
- O título do teclado ao pedir mudança num bloco de código do terminal apontava para um texto que já não existia na memória.

## 1.1.0-rc.3 — 2026-12-30

Chat e Ditado sem o erro "falha na conexão segura … X509 - A…": o pacote de certificados ganhou a raiz que o Google ainda usa, e o erro de conexão aparece em português, curto.

### Corrigido

- **"Falha de rede: falha na conexão segura com generativelanguage.googleapis.com: X509 - A…"** (foto da placa, com o Wi-Fi já conectado). O pacote de certificados raiz vem da lista da Mozilla, que em 2025 tirou a "GlobalSign Root CA" (de 1998, por idade, sem comprometimento). O Google continua mandando, no topo das cadeias padrão, a GTS Root R1 e a GTS Root R4 assinadas por ela (Leaf ← WR2/WR6 ← GTS Root R1 ← GlobalSign Root CA). A checagem do Arduino-ESP32 2.0.17 só procura no pacote o emissor do último certificado enviado, então falhava com "X509 - A fatal error occurred", mesmo com a GTS Root R1 no pacote. Vale para o Gemini e para certificados que o Google emite para outros sites, como já foi o caso do `api.anthropic.com` (Claude). Confirmado no código do núcleo e na documentação do Google; o texto da tela estava cortado, então a confirmação final é a placa conectar. Agora o pacote tem 118 raízes: as da Mozilla e a GlobalSign Root CA (`data/cert/extra_roots.pem`, com o SHA-256 fixado em `tools/gen_ca_bundle.py`).
- **Mensagem de erro cortada.** O texto do mbedTLS não cabia nas duas linhas da tela. Agora vem um motivo curto primeiro, depois o servidor: "certificado do servidor não reconhecido", "pouca memória para a conexão segura", "certificado inválido ou relógio errado", "o servidor não respondeu a tempo", "servidor não encontrado (DNS)" (`net/TlsError.h`). O texto completo, o código e a memória interna livre vão para o log serial.
- O mascote fica laranja também nas telas de erro. Ele aparecia cinza, e na placa parecia cor errada.

### Adicionado

- `tests/host/test_ca_bundle.cpp`: refaz a busca do núcleo no pacote (ordem e nomes) e confere que acha as raízes das APIs (GlobalSign Root CA, GTS Root R1 e R4, ISRG Root X1 e X2); falha com o pacote anterior. Testa também os motivos curtos.

### Alterado

- Versão 1.1.0-rc.3.

## 1.1.0-rc.2 — 2026-12-30

Falar na placa e o computador fazer: o aplicativo "Voz no PC" e o programa T-Embed PC para Windows. Testado num Windows real e no simulador; ainda não na placa.

### Adicionado

- **Voz no PC.** Aplicativo novo no Início: fale no microfone da placa e o computador faz, como "abra o Chrome e pesquise receita de pão no navegador e entre no YouTube". A gravação vai pelo cabo USB, então não depende do Wi-Fi. A tela mostra a fala entendida, o andamento e o resultado, e pergunta antes de desligar, fechar janelas ou enviar um texto digitado.
- **T-Embed PC** (`pc/`), o programa do Windows que recebe a fala: transcreve no próprio computador (Whisper), entende os pedidos comuns sem chave e as frases livres com a API do Claude, e executa só uma lista fechada de ações. Também recebe os arquivos enviados pela placa. Instalador `Instalar.bat`, para baixar na página do Web Flasher.
- Protocolo USB: envio de gravação da memória (`VOICE_OFFER`), estados, confirmação e resposta do comando (`usb/VoiceLink`). Detalhes em `docs/PC_VOICE.md`.
- Testes: comando de voz de ponta a ponta entre o código da placa e o programa do PC, e um CI no Windows que instala o programa e abre aplicativos, navegador, teclado e fala de verdade.
- Telas do "Voz no PC" no simulador (`tests/sim`).

### Corrigido

- Digitar no PC: na tela "Pronto", segurar o botão não voltava ao Início.

## 1.1.0-rc.1 — 2026-12-30

Interface nova em todas as telas, inspirada no Claude, com o mascote laranja em pixels, e um motor de desenho mais fluido. Conferida no simulador; ainda não testada na placa.

### Corrigido

- **O destaque laranja aparecia azul claro.** `include/TftSetup.h` forçava a ordem de cores RGB; a LilyGo e o Bruce usam BGR neste painel. O laranja saía azul e o visual parecia outro. Quem tinha ligado "Trocar vermelho e azul" para compensar não precisa mexer: o ajuste antigo é ignorado.
- LEDs do terminal com IA: a cor de tela de 16 bits era passada no lugar da cor do LED e saía errada.

### Alterado

- **Identidade visual.** Fundo quase preto quente, texto creme, um só destaque (terracota), títulos em serifa (Source Serif 4), ícones Lucide. O mascote entra andando no boot e mostra o que a placa faz: ouvindo, pensando, contente, com problema. LEDs de boot e avisos na mesma cor.
- **Início.** Saudação pela hora (com o seu nome, se preencher Configurações → Seu nome), data, estado do Wi-Fi e da IA e uma fileira de apps em que o selecionado abre com o nome e um resumo.
- **Todas as telas redesenhadas**: chat, teclado, ditado, terminal, arquivos, editor e revisão da IA, scripts, USB, Hardware Lab, Sistema e Configurações. Toda tela com ação diz no rodapé o que o clique, o giro e o botão fazem.
- **Mais fluido.** O firmware desenha num quadro próprio (`Canvas`) e envia só o que mudou; a transição entre telas desenha a tela nova uma vez e depois só copia pixels; o SPI da tela passa de 40 para 80 MHz na interface, a velocidade do Bruce nesta placa. O boot e o modo de segurança seguem em 40 MHz. No simulador, um passo numa lista envia 6% da tela por quadro e o Início parado não envia quase nada.
- Teclado: a aba "∑" virou "mat"; com o campo vazio, o botão de usuário sai.
- "Digitar no computador" e "Enviar ao computador" agora têm o título curto "Digitar no PC" e "Enviar ao PC".
- Versão 1.1.0-rc.1.

### Adicionado

- Configurações → Tela → "Velocidade da tela" (80 ou 40 MHz), para o caso de riscos ou pontos na imagem.
- Configurações → "Seu nome", usado só na saudação e guardado na placa.
- **Simulador da interface** (`tests/sim/`): as telas reais compiladas para o computador, um PNG de cada uma e GIFs das animações. Falha se o painel divergir do quadro, se um passo de lista enviar pixels demais ou se faltar um caractere nas fontes. Roda no CI, que guarda as imagens no artefato `telas`.

## 1.0.0-rc.7 — 2026-12-30

Wi-Fi: a busca de redes passa a ser feita pelo próprio firmware, com todos os campos preenchidos, os erros do driver aparecem no diagnóstico, e um teste de Wi-Fi isolado entra no Web Flasher.

### Corrigido

- **Busca de redes lenta, que passava do limite do núcleo.** Confirmado no código-fonte do Arduino-ESP32 2.0.17 (ainda não na placa): `WiFi.scanNetworks()` monta a configuração da busca na pilha sem zerá-la, e dois campos ficam com o lixo que estiver lá, o tempo da busca passiva e o tempo no canal de origem. O driver usa esse tempo nos canais que ouve em modo passivo (12 e 13 por padrão), até 1,5 s em cada. É a explicação provável das buscas de mais de 6 s do log da rc.4. A Espressif corrigiu o mesmo erro no núcleo 3.x (arduino-esp32 PR 10282, "Make sure scan struct is cleared before set"), que é o núcleo do Bruce. Agora o firmware chama `esp_wifi_scan_start` com a configuração zerada e preenchida (ativa de 100 a 300 ms por canal, passiva de 360 ms) e espera o aviso de fim de busca do driver (`SCAN_DONE`).
- **Respostas do driver ignoradas.** A conexão era pedida com `WiFi.begin()` e `WiFi.reconnect()` sem olhar a resposta; se o driver recusasse (por exemplo, rádio ainda ocupado com uma busca), a placa esperava 25 s por um evento que não vinha. Agora a conexão é pedida com `esp_wifi_connect()`, a busca em andamento é parada e o pedido refeito quando o driver responde "ocupado" (`ESP_ERR_WIFI_STATE`), e uma recusa conta como tentativa e é repetida 1,5 s depois (`wifi::Attempt::refused`).

### Alterado

- Roteadores WPA3 e WPA2/WPA3: a conexão oferece os dois métodos de senha do WPA3 (SAE "hunt-and-peck" e "hash-to-element"). Provável ajuda com roteadores que exigem o segundo; não confirmado.
- Versão 1.0.0-rc.7.

### Adicionado

- **Teste de Wi-Fi no Web Flasher** (botão "Gravar teste de Wi-Fi"; `env:wifi_test`, `src/diag/wifi/`). Uma imagem só com o rádio, a tela e o console, gravada sempre sem apagar a flash para usar as redes já salvas (lidas da NVS, só leitura; a senha nunca aparece, só o tamanho e se tem espaço no começo ou no fim). Ela mede a busca do núcleo e a busca corrigida, mostra a rede salva (sinal, canal, segurança, pontos de acesso), tenta conectar de três formas (padrão do núcleo com reconexão automática, ajustes da rc.7 com até 4 tentativas, potência de transmissão de 8,5 dBm) e, conectada, testa DNS, HTTP (`generate_204`) e HTTPS até `api.anthropic.com` com o pacote de certificados do firmware (resposta 401 esperada, sem chave). O resumo fica na tela, nos LEDs e no botão "Ver resultado do teste de Wi-Fi". Também aceita `wifi add "nome" "senha"` só para aquela execução.
- Diagnóstico do Wi-Fi: linha "Driver recusou" (busca ou conexão, com o nome do erro) e aviso quando o driver informa falha na busca; o mesmo em `wifi diag`.
- `tests/host/test_wifi.cpp`: recusa do driver repetida depois da folga, desistência depois da última tentativa e recusa de uma tentativa anterior ignorada.
- O teste de tela foi para `src/diag/display/`.

## 1.0.0-rc.6 — 2026-12-15

Wi-Fi: várias tentativas em cada conexão, como o Bruce, e uma tela de diagnóstico que mostra por que não conecta.

### Corrigido

- **"Ele tenta e tenta, mas nunca conecta".** Cada tentativa fazia uma única associação ao roteador: na primeira recusa ela terminava em 1,5 s, a placa esperava (5, 10, 20… s) e começava outra tentativa de uma associação só. Muitos roteadores recusam a primeira associação depois que o aparelho saiu (motivos 2, 15 ou 205) e aceitam a seguinte; o Bruce conecta nesses roteadores porque o núcleo dele (Arduino-ESP32 3.x, reconexão automática ligada) repete a associação durante os 10 s de espera, e o nosso núcleo (2.0.17) só repete uma vez por boot. Agora cada tentativa faz até 4 associações em até 25 s (`wifi::Attempt`, em `include/services/WiFiLogic.h`), com 1,5 s de folga depois de cada recusa para a repetição do próprio núcleo, e dá ao DHCP mais 15 s quando o roteador já aceitou a associação.
- **Rede salva fora da lista da busca.** Só as 12 primeiras redes da busca eram consideradas; num prédio com 30 redes a rede salva podia ficar de fora e não ter o ponto de acesso escolhido. Agora a busca procura as redes salvas entre todas as redes ouvidas, e a lista da tela mostra as 12 mais fortes.
- **Roteadores com WPA (TKIP).** O núcleo exige WPA2 por padrão e respondia "rede não encontrada" para roteadores antigos só com WPA. Agora WPA é aceito; WEP continua de fora.
- **Roteador nos canais 12 e 13.** O driver começa no modo "mundial", que só escuta os canais 12 e 13 e não transmite neles até o roteador anunciar o país. Agora o país é BR (canais 1 a 13, Anatel), e o do roteador vale depois de conectar.
- **Queda com a conexão ativa.** A placa esperava 2 s, fazia uma busca completa e só então reconectava. Agora volta direto ao mesmo roteador (com as 4 associações) e só faz a busca se essa tentativa falhar.

### Adicionado

- **Configurações → Wi-Fi → Diagnóstico.** Estado da tentativa em andamento ("tentativa 2 de 4", "pedindo IP"), a rede salva na última busca (sinal, canal e segurança, em vermelho se o sinal for fraco ou a segurança não for suportada, "não apareceu" se ela não estava na busca), duração e número de redes da busca, o motivo da última falha, os códigos do driver, a memória interna livre, "Tentar conectar agora" e uma dica do que fazer: rede que não aparece (o T-Embed só enxerga 2,4 GHz), senha recusada, roteador que não responde (só WPA3), sem IP do DHCP, sinal fraco, roteador cheio, segurança não suportada (WEP, Enterprise).
- `wifi diag` no terminal da placa e no console USB (Web Flasher) com o mesmo diagnóstico; o relatório de diagnóstico (`diag`) também o inclui, sem o nome da rede.
- Serial: associação ao roteador, cada tentativa, rede salva vista na busca (sinal, canal, segurança) e falhas com os códigos. `LOGS/system.log`: falhas com sinal, canal, segurança, número de tentativas e códigos, sem o nome da rede.
- `tests/host/test_wifi.cpp`: roteador que recusa a primeira associação, folga para a repetição do núcleo, senha errada desiste depois de 4 tentativas, tempo do DHCP, limite da tentativa, códigos guardados, dicas e o tamanho das linhas da dica. O relatório de diagnóstico ganhou o teste das linhas do Wi-Fi.

### Alterado

- Versão 1.0.0-rc.6.

## 1.0.0-rc.5 — 2026-12-13

Wi-Fi: a busca de redes não é mais dada como falha aos 6 s, e a rede salva é tentada mesmo quando não aparece na busca.

### Corrigido

- **Busca de redes "falhou (-2)" e a placa nunca conectava.** O log da placa mostrou `Wi-Fi: a busca falhou (-2)` 6 s depois de cada busca, seguido de "nenhuma rede salva conectou". No Arduino-ESP32 2.0.x a busca assíncrona tem um limite fixo de 20 × 300 ms = 6 s; passado esse tempo, `WiFi.scanComplete()` devolve -2 mesmo com o rádio ainda procurando, e buscas de 6 a 10 s são comuns com a faixa de 2,4 GHz movimentada (a própria Espressif subiu o limite do WiFiMulti para 60 s por isso). Agora a busca espera o resultado até 20 s (`wifi::scanStep`, em `include/services/WiFiLogic.h`); se não terminar, é parada antes de conectar.
- **Rede salva que não aparece na busca nunca era tentada.** Sem a rede na lista da busca (busca que falhou, rede oculta ou que não respondeu a tempo), a rodada terminava sem tentar nada. Agora, depois das redes vistas na busca, as redes salvas que não apareceram são tentadas pelo nome, e o próprio driver procura por elas (também serve para rede oculta).

### Adicionado

- Serial: duração da busca e número de redes. `LOGS/system.log`: busca que não terminou e busca sem nenhuma rede salva à vista.
- `tests/host/test_wifi.cpp`: a busca continua esperando depois do -2 dos 6 s, termina com o resultado, desiste no limite próprio e quando não começou.

### Alterado

- Versão 1.0.0-rc.5.

## 1.0.0-rc.4 — 2026-12-13

Wi-Fi: conexão que não fica tentando sem parar, e o motivo de cada falha à vista.

### Corrigido

- **Novas tentativas de conexão abortadas em 2 s.** No Arduino-ESP32 2.0.x, `WiFi.status()` não volta ao estado inicial quando `WiFi.begin()` começa outra tentativa: depois da primeira falha ele continua mostrando "rede não encontrada" ou "falha". O código tratava esse resto da tentativa anterior como falha da nova e desistia 2 s depois de começar, antes de o roteador responder (autenticação, chave e DHCP levam de 2 a 5 s). Resultado: depois de uma queda ou falha, a placa ficava tentando várias vezes sem conseguir. Agora cada tentativa é julgada pelos eventos de desconexão do driver que chegam depois de ela começar (`include/services/WiFiLogic.h`): a desconexão pedida pelo próprio firmware não conta, uma falha real encerra a tentativa 1,5 s depois (o núcleo do Arduino pode tentar de novo uma vez sozinho) e, sem evento, o limite continua 15 s.
- **Ponto de acesso escolhido pelo driver.** Sem o BSSID, o driver procura a rede de novo e conecta no primeiro ponto de acesso que achar com aquele nome, que pode ser o mais fraco (repetidores, redes mesh). Agora a conexão vai direto ao ponto de acesso mais forte da busca, com BSSID e canal, como o Bruce faz; se uma rodada inteira falhar, a seguinte deixa o driver procurar (o roteador pode ter mudado de canal).
- **Economia do rádio com a tela ligada.** O padrão do ESP32 é o modem dormir entre os beacons do roteador, o que aumenta a latência e, com alguns roteadores e sinal fraco, derruba a conexão ("sinal do roteador perdido"). Agora o rádio fica sempre acordado com a tela ligada e só economiza com a tela desligada.

### Adicionado

- **Motivo de cada falha e queda.** Configurações → Wi-Fi mostra o motivo da última falha ("senha incorreta", "rede não encontrada", "sinal do roteador perdido", "senha recusada ou sinal fraco"…); `status` no terminal e o relatório de diagnóstico mostram as quedas desde o boot e o último motivo; `LOGS/system.log` registra conexões (sinal e canal), falhas e quedas com o motivo, sem o nome da rede nem a senha.
- `tests/host/test_wifi.cpp`: roteador lento não é abortado, evento da tentativa anterior e desconexão do próprio firmware ignorados, falha real com espera, volta do relógio, textos dos motivos. O relatório de diagnóstico ganhou o teste da linha de quedas.

### Alterado

- Versão 1.0.0-rc.4.

## 1.0.0-rc.3 — 2026-12-13

Encoder: um clique, um passo, mesmo com o encoder do T-Embed gasto, e o clique do encoder sem mexer na seleção.

### Corrigido

- **Encoder que "multiplica" o giro.** Com o uso, os contatos do encoder do T-Embed passam a trepidar, o detente gasto deixa o botão parar entre duas posições e empurrar o eixo mexe nos contatos; um clique para o lado virava dois ou três passos, às vezes um para trás. O contador antigo somava transições e soltava um passo a cada duas, em qualquer ponto do giro e sem esquecer o que sobrava, então a trepidação no meio do clique, na chegada ou parado virava passos extras (a sequência de um clique com repique na chegada dava "direita, esquerda, direita"). A decodificação nova (`include/hardware/EncoderLogic.h`), escrita para este projeto:
  - conta as transições **a partir de onde o botão parou** e só dá um passo com um detente inteiro (2 transições no T-Embed) no mesmo sentido; depois de **200 ms** parado, o que sobrou do giro anterior é descartado e a posição atual vira a origem. Assim, um contato piscando com o botão parado, ou os dois contatos piscando quando ele para no meio do caminho, nunca completam um passo;
  - só entrega um passo isolado depois de **6 ms** sem mudança, então um repique que completa um passo e volta não gera nada; num giro rápido os passos saem na hora (todos menos o último), sem atraso;
  - ignora um salto impossível (os dois contatos mudando juntos), em vez de adivinhar a direção.
- **Clique do encoder e giro se atrapalhando.** O eixo é ao mesmo tempo o botão principal:
  - um aperto até **150 ms** depois de um passo é o eixo empurrado de lado ao girar: não vira clique nem toque longo, e o giro continua contando (cliques de propósito vêm 285 ms ou mais depois do último passo);
  - enquanto o encoder está apertado de propósito, e até 30 ms depois de soltar, os passos não contam: são os contatos mexendo com o empurrão, e não movem mais a seleção na hora do clique;
  - o botão lateral não tem essas esperas.
- **Leitura da entrada fora do laço principal.** O encoder e os botões agora são lidos por uma tarefa própria ("entrada", a cada 2 ms, acima do laço principal); antes, desenhar a tela atrasava a leitura dos botões e o clique podia ser comparado com o giro fora de ordem. Giros e cliques feitos durante o boot são descartados antes de a interface abrir.

As regras de descartar o resto do giro depois de parado e de proteger o clique (os tempos de 150 ms e as medições de 30 a 45 ms e 285 ms) vêm do que o port do Flipper Zero para ESP32 ([Sor3nt/Flipper-Zero-ESP32-Port](https://github.com/Sor3nt/Flipper-Zero-ESP32-Port)) mediu neste mesmo encoder; a tabela de quadratura é a mesma do Bruce (biblioteca RotaryEncoder). O código aqui é próprio. A sensibilidade em Configurações → Entrada continua: alta (1 transição por passo), normal (2, o padrão do T-Embed) e baixa (4).

### Adicionado

- `tests/host/test_input.cpp`: cliques limpos, trepidação parada, repique na chegada e no meio do clique, borda perdida, resto de giro descartado depois de parado, botão parado entre posições com os dois contatos piscando, clique muito lento com pausa no meio, giro rápido (10 cliques em 20 ms), as três sensibilidades, empurrão ao girar, clique de propósito depois de girar, contatos mexendo ao apertar e ao soltar, giro com o encoder apertado e a volta do contador de milissegundos.

### Alterado

- Versão 1.0.0-rc.3.

## 1.0.0-rc.2 — 2026-12-13

Correção da tela apagada depois de gravar pelo Web Flasher. A causa exata ainda não foi confirmada na placa; esta versão corrige o que diferia do Bruce e do firmware de fábrica da LilyGo e passa a mostrar na tela onde o boot para.

### Corrigido

- **Web Flasher**: a gravação forçava o modo QIO no cabeçalho do bootloader (byte 2 em 0x0), sem refazer o SHA-256 que o próprio cabeçalho declara. O PlatformIO gera esse cabeçalho em DIO de propósito (o segundo estágio do bootloader é que liga o QIO), e o Bruce, o esptool e o firmware de fábrica gravam o arquivo como foi gerado. Agora o flasher usa `keep` para modo, frequência e tamanho e grava os arquivos sem alterar nada.
- **Web Flasher**: o esptool-js vinha da última versão publicada no CDN a cada acesso; agora a versão é fixa (0.7.1).
- **Web Flasher**: uma página aberta antes de uma publicação nova tentava baixar os arquivos da release anterior, que cada publicação remove, e falhava com HTTP 404. Agora o manifesto é lido de novo na hora de gravar.

### Adicionado

- **A tela acende primeiro**: o display é iniciado logo depois de ligar a alimentação dos periféricos, antes de memória, configurações, LEDs, MicroSD, Wi-Fi e IA. Abaixo do título aparecem a versão e a etapa em andamento ("Iniciando: Wi-Fi"), então um travamento no boot fica visível sem cabo serial.
- **Etapa do boot na memória RTC**: se a placa reiniciar (pânico, watchdog, botão de reset) no meio do boot, o próximo início mostra em amarelo "Boot anterior parou em: <etapa>", escreve no console serial e no `system.log`. Lógica testada em `tests/host/test_health.cpp`.
- **Teste de tela** no Web Flasher (botão "Gravar teste de tela"): uma imagem mínima (`env:display_test`, `src/diag/DisplayTest.cpp`) que segue a sequência do firmware de fábrica e só alterna vermelho, verde, azul e branco na tela, com os LEDs acompanhando. Se ela acende e a T-Embed AI não, o problema está no firmware; se ela também não acende, está na gravação.
- **Instalação limpa** (marcada por padrão): apaga toda a flash antes de gravar a imagem oficial ou o teste. Recomendada na primeira instalação ou vindo de outro firmware; apaga o Wi-Fi e as chaves salvas.
- **Imagem única** (`…-completo.bin`, gravar em 0x0) da T-Embed AI e do teste de tela, para outros gravadores (ESP Web Tools, esptool, o gravador on-line da Espressif).
- CI: compila também o teste de tela, mostra no resumo o cabeçalho de cada imagem (modo e tamanho da flash, SHA-256) e confere o manifesto antes de publicar.

### Alterado

- Versão 1.0.0-rc.2. Nomes de pasta e arquivo da release no Web Flasher trocam o `+` da versão por `-`.

## 1.0.0-rc.1 — 2026-12-13

Fase 9 (refinamento). Todas as fases da especificação estão completas no código. É uma versão candidata porque nada foi testado na placa ainda.

### Adicionado

- **Registro de boot** na memória RTC: motivo de cada reinício (ligada, botão de reset, reinício pelo sistema, pânico, watchdog, queda de tensão), falhas seguidas, duração e última tela da sessão anterior, menor memória interna livre.
- **Modo de segurança** depois de 3 falhas seguidas (pânico, watchdog ou queda de tensão antes de 60 s de uso estável): o Wi-Fi não conecta sozinho e o diário de arquivos não é aplicado. LEDs âmbar, aviso na tela e linha no Sistema; "Reiniciar normalmente" sai dele.
- **Watchdog** de tarefas de 30 s no laço principal. Salvar arquivos grandes no editor e carregar conversas longas alimentam o watchdog.
- **Monitor de memória interna** (livre, mínimo, maior bloco) com aviso quando fica baixa ou crítica.
- **Log do sistema** em `/T-EMBED-AI/LOGS/system.log` (até 64 KB, com o arquivo anterior guardado).
- **Relatório de diagnóstico**: Sistema → Salvar relatório, `diag [salvar]` no terminal (54 comandos) e `diag` no console serial. Sem senhas, chaves, nomes de rede ou MAC; o `tools/check-project.mjs` confere.
- **Configurações → Tela**: "Desligar a tela após" (1, 2, 5, 10 ou 30 min, ou nunca; padrão 5 min) e "Economia de energia" (CPU a 80 MHz com a tela desligada; padrão ligada). Com a tela desligada: backlight apagado, painel ST7789 em sleep, LEDs apagados, nenhum quadro desenhado e laço mais lento; os apps continuam rodando.
- **Sistema**: novas linhas (modo de segurança, último reinício, memória mínima, maior bloco, tempo por quadro, CPU atual), atualização a cada segundo e as ações "Salvar relatório de diagnóstico" e "Reiniciar".
- `docs/TEST_PLAN.md`: roteiro da primeira sessão de testes na placa, em seis rodadas, com tabela de resultados. `docs/VALIDATION.md`: protocolo da Fase 9 e matriz dos critérios de aceitação da seção 24.
- CI: relatório de memória (seções e os 30 maiores símbolos em RAM estática) no resumo de cada build; testes de estabilidade e energia no computador (`tests/host/test_health.cpp`).

### Alterado

- O CC1101 entra em repouso (SPWD) no boot; ocioso ele gasta cerca de 1,7 mA.
- Escurecer a tela saiu do AppManager para o novo PowerManager.
- O tempo de cada quadro (desenho e envio ao display) é medido.
- **Memória**: os apps (Chat, Terminal, Arquivos, Editor, Scripts, USB, Hardware Lab, Sistema, Configurações e IA) passaram da RAM interna para a PSRAM (`core/PsramBox.h`). Eles só são usados pela tarefa da interface, nunca por interrupções. O relatório de memória do CI mostrou que o objeto do sistema ocupava 35,9 KB de RAM interna; agora ocupa 7,4 KB, e 28,5 KB ficam livres para Wi-Fi, TLS e FreeRTOS.
- Tamanho medido no CI: RAM estática 23,5% (77.036 de 327.680 bytes; era 32,2% na 0.9.0), flash 32,7% (2.403.001 de 7.340.032 bytes; era 32,6%).
- Versão 1.0.0-rc.1. O empacotador do Web Flasher passou a aceitar versões com pré-lançamento e build, como `1.0.0-rc.1+abc1234`.

### Corrigido

- As opções do painel (inverter cores, trocar vermelho e azul) eram enviadas ao display sem a trava do barramento SPI que o MicroSD compartilha.
- O Sistema lia o espaço do MicroSD sem a trava do barramento.

### Conhecidas / pendentes

- Nada desta versão foi validado na placa física; compilação e testes no computador não provam o funcionamento. O roteiro está em [docs/TEST_PLAN.md](docs/TEST_PLAN.md).
- A CPU a 80 MHz com a tela desligada precisa ser confirmada na placa (Wi-Fi, PSRAM octal, USB). Se houver problema, desligue "Economia de energia".
- A criptografia de flash e NVS não foi ativada: é irreversível e fica para depois da validação.
- O registro de boot vive na RTC e some quando a placa perde toda a alimentação, então uma queda de tensão que desliga tudo pode não contar como falha.

## 0.9.0 — 2026-12-13

### Adicionado

- **Hardware Lab** (Início, entre USB e Sistema; `lab` no terminal): banco de testes com 11 seções, descritas em [docs/HARDWARE_LAB.md](docs/HARDWARE_LAB.md).
  - **Display**: 9 cores sólidas, gradientes R/G/B/cinza e arco-íris, xadrez de 1 pixel, linhas, grade com borda, orientação pelos quatro cantos, brilho 1–16 do AW9364 e animação com contador de quadros por segundo.
  - **Encoder e botões**: mostrador que acompanha o encoder e contadores de cada evento (segurar voltar para sair).
  - **LEDs**: um por vez para conferir a ordem, cores puras, arco-íris e apagados, com o desenho do que deve aparecer.
  - **Microfone**: gravação de 5 s com pico, RMS, ruído de fundo, offset DC e cortes, veredito, ouvir no alto-falante e salvar WAV.
  - **Alto-falante**: driver novo do MAX98357A (I2S1) com tons de 440 Hz e 1 kHz, varredura, escala, a última gravação e volume perceptivo.
  - **NFC**: driver não bloqueante do PN532 (I²C), versão do chip e identificação de cartões ISO 14443-A (UID, ATQA, SAK, tipo provável), reinício pelo pino de reset.
  - **CC1101**: identificação após reset e medição contínua do nível de RF em 315, 433,92, 868,35 e 915 MHz com a chave de antena da placa (só recepção).
  - **nRF24**: sonda do módulo externo opcional, sob confirmação, com CE sempre desligado.
  - **Infravermelho**: receptor com decodificação de NEC, NEC estendido, Samsung32 e Sony SIRC e linha do tempo dos pulsos; reenvio de um código decodificado do seu controle, uma vez, com duas confirmações.
  - **Bateria**: todos os dados de leitura do BQ27220 (inclui corrente e potência médias, ciclos, capacidade de projeto, estado) e do BQ25896 (entrada USB, estado da carga, alimentação, VSYS, falhas, identificação).
  - **MicroSD**: tipo e tamanho do cartão, espaço, conferência das 16 pastas do sistema, teste de gravação e leitura de 512 KB com verificação byte a byte e velocidade, criar pastas, remontar.
- Testes no computador da lógica do Lab (`tests/host/test_lab.cpp`, no CI): IR com distorção de receptor e quadros corrompidos, quadros e checksums do PN532, contas do CC1101, veredito do nRF24, decodificação dos chips de energia, gerador de tons, medidor de nível e padrão do teste do MicroSD.
- Terminal: comando `lab` (53 comandos).

### Segurança

- Nenhum caminho de transmissão de rádio no firmware: o driver do CC1101 não tem STX/SFSTXON/SFTX nem escreve na PATABLE ou no FIFO de transmissão; o do nRF24 nunca liga o CE nem tem comandos de payload; o do PN532 só identifica (sem troca de dados, autenticação, gravação ou emulação). `tools/check-project.mjs` falha no CI se isso mudar, e também se o envio de IR aparecer fora da tela de confirmação do Lab.
- Os chips de energia continuam só em leitura.
- O LED IR fica desligado desde a inicialização; periféricos do Lab desligam ao sair de cada tela (campo NFC, receptor CC1101 em SPWD, receptor IR, I2S).

### Alterado

- O Início passou a ter Chat, Terminal, Arquivos, Editor, Scripts, USB, Hardware Lab, Sistema e Configurações.
- `App::ownsBacklight()`: a tela de brilho do Lab controla o backlight sem o escurecimento automático.
- Tamanho medido no CI: RAM estática 32,2% (105.396 de 327.680 bytes; era 29,5%), flash 32,6% (2.390.129 de 7.340.032 bytes; era 31,9%).

### Conhecidas / pendentes

- Nada desta versão foi validado na placa física ainda; o protocolo da Fase 8 está em [docs/VALIDATION.md](docs/VALIDATION.md).
- A medição do CC1101 é um indicador de nível, não um analisador calibrado; a frequência da portadora IR não pode ser medida (o receptor entrega o sinal demodulado).

## 0.8.0 — 2026-12-13

### Adicionado

- **Scripts Python e JavaScript no aparelho**, com motores reais compilados no firmware: **MicroPython 1.29.0** (porta embed) e **QuickJS-ng 0.18.0** (ES2023). A comparação com Duktape, JerryScript, mJS, Elk, PocketPy e o QuickJS original, e o porquê da escolha, estão em [docs/SCRIPTS.md](docs/SCRIPTS.md). C++ continua só como código-fonte: não há interpretador nem compilador.
- **App Scripts** (Início, depois do Editor): Executar script… (escolhe `.py`, `.js` ou `.mjs` em `SCRIPTS`), novo script Python ou JavaScript (abre no editor), instalar 8 exemplos (`ola`, `leds_arco_iris`/`leds`, `arquivos`, `primos`, `async`; nunca sobrescreve), pasta `SCRIPTS`, permissões padrão e a página "Sobre e limites".
- **Tela de confirmação** antes de toda execução: nome, motor, linhas, tamanho e as permissões (arquivos: nenhum, ler a pasta ou ler e gravar na pasta; LEDs; tempo máximo de 10 s a 30 min ou sem limite; memória de 256 KB a 2 MB). Código vindo da IA aparece como "Gerado pela IA: revise antes de executar". Nada roda antes de "Executar agora".
- **Console de execução**: saída e erros (em vermelho) com quebra de linha, rolagem, estado e tempo; `input()` e `prompt()` pelo teclado virtual (a espera não conta no limite); clicar ou apertar o botão para o script. No fim: tempo, memória usada e, em caso de erro, a linha e a mensagem, com executar de novo, abrir no editor na linha do erro, pedir à IA para corrigir (volta como diferença para revisar), salvar o script, salvar a saída em `<nome>-saida.txt` e copiar a saída.
- **Executar** em Arquivos (folha de ações de `.py`/`.js`), no Editor (roda o texto da tela, salvo ou não, e "Voltar ao editor" vai à linha do erro) e no visualizador de blocos de código do Chat e do Terminal.
- Terminal: `run <arquivo|n>`, `python <arquivo|n>` (`py`, `python3`) e `js <arquivo|n>` (`node`), onde `n` é um bloco de código da sessão; `scripts` abre o app. São 52 comandos.
- Python: `print`, `input`, `open` (texto e binário, `with`), `os` e `os.path`, `json` (com `load`/`dump` em arquivos e `indent`/`sort_keys`), `re`, `math`, `cmath`, `random`, `time`, `struct`, `array`, `collections`, `heapq`, `binascii`, `io`, `sys`, inteiros grandes e `float` duplo. JavaScript: `console`, `print`, `prompt`, `sleep`, timers, Promises e `async/await`, `fs` (com apelidos ao estilo Node). Nos dois, o módulo `tembed` para os LEDs e as permissões.
- A IA do terminal e do editor recebe o que existe em cada motor, para escrever código que roda aqui.
- Testes no computador: regras de caminho da sandbox e os dois motores reais rodando mais de 60 casos (saída, linha do erro, entrada e cancelamento, parada e tempo máximo mesmo com `try/except` e durante `sleep`, falta de memória, recursão, `sys.exit`, módulos, arquivos com e sem permissão, tentativas de sair da pasta, imports, timers, Promises, LEDs) e conferindo que toda a memória volta. O CI baixa os motores (`tools/runtimes/fetch.sh`, commits conferidos) e exige esses testes.

### Segurança

- Scripts só alcançam a própria pasta (e subpastas); código na raiz do cartão, em `/T-EMBED-AI` ou em `CONFIG`, `TEMP` e `ASSETS` recebe a pasta da linguagem. Nomes inválidos e `..` para fora são recusados.
- Sem acesso a rede, Wi-Fi, chaves de API, rádios, IR, GPIO e configurações: os motores só falam com a placa pela interface `script_host_t`. `tools/check-project.mjs` falha se `machine`, `network`, `socket`, `ssl`, `os` nativo ou VFS forem ligados no MicroPython.
- Parar e tempo máximo não podem ser capturados pelo script (VM abort no MicroPython, interrupt handler no QuickJS).
- Memória do interpretador limitada na PSRAM; tarefa própria com pilha de 32 KB; recursão profunda vira erro em vez de travar a placa.

### Alterado

- O Início passou a ter Chat, Terminal, Arquivos, Editor, Scripts, USB, Sistema e Configurações.
- Para compilar é preciso rodar `bash tools/runtimes/fetch.sh` uma vez (veja [docs/BUILD.md](docs/BUILD.md)).
- Tamanho medido no CI: RAM estática 29,5% (96.556 de 327.680 bytes; era 27,1% na 0.7.0) e flash 31,9% (2.341.173 de 7.340.032 bytes da partição do app; era 23,0%). Os dois motores somam cerca de 650 KB de flash.

### Corrigido

- A linha do erro de um script Python voltava como 0: o nome do script era guardado depois do `nlr_push()` (setjmp) sem `volatile` e se perdia quando a exceção voltava pelo `longjmp`.
- O MicroPython não compilava com a newlib do ESP-IDF (`SSIZE_MAX` ausente): `MP_SSIZE_MAX` e `sys/types.h` vêm do `mpconfigport.h`, como na porta oficial do esp32.

### Conhecidas / pendentes

- Nada desta versão foi validado na placa física ainda; a compilação no CI e os testes no computador não provam o funcionamento no ESP32-S3. O protocolo da Fase 7 está em [docs/VALIDATION.md](docs/VALIDATION.md).
- Um script por vez; sem modo interativo (REPL), `pip`, `require`/`import` de módulos JS, threads ou rede.
- A pilha de 32 KB limita a profundidade de recursão (medir na placa).

## 0.7.0 — 2026-12-13

### Adicionado

- **USB** (app no Início, depois do Editor): modo console ou modo USB, estado do cabo, do computador (conectado ou em repouso), do programa receptor e do Caps Lock, e as opções do teclado. Detalhes em [docs/USB.md](docs/USB.md).
- **Modo USB**: a placa liga sempre no modo console (Web Flasher e console serial). "Ativar modo USB" passa o USB para um teclado HID + porta de dados CDC (VID `303A`, PID `4005`) até reiniciar; "Voltar ao modo console" devolve os pinos ao console e reinicia.
- **Digitar no computador** pelo teclado USB, com layouts **Português (Brasil ABNT2)**, **Inglês (EUA)** e **Inglês (EUA internacional)**: acentos por teclas mortas, ç, AltGr, tabulação como Tab ou 4 espaços, opção de remover o recuo (editores que indentam sozinhos) e quebras de linha como Enter, Shift+Enter ou espaço.
- Tela de prévia antes de digitar: o texto, o layout, a velocidade, o tempo estimado, os caracteres que o layout não tem (pulados e mostrados, nunca trocados) e o aviso de que quebras de linha viram Enter. A digitação só começa em "Digitar agora", depois de 3 s de contagem; durante ela, clicar pausa e continua, girar muda a velocidade (8 a 120 teclas/s) e o botão cancela.
- **Teclas e atalhos**: Enter, Tab, Esc, Backspace, Delete, setas, Ctrl+C/V/X/Z/A/S e Alt+Tab, enviados um por vez quando escolhidos.
- **Enviar ao computador** pela porta de dados USB, com protocolo próprio: id de transferência, nome, tamanho, blocos numerados de 4 KB com CRC-32, confirmação de cada bloco, reenvio por tempo ou pedido, CRC-32 do arquivo inteiro, cancelamento dos dois lados, progresso e velocidade na tela.
- **Programa receptor** `tools/tembed_receiver.py` (Python 3 + pyserial), também para baixar na página do Web Flasher: encontra a placa pelo VID/PID, salva na pasta escolhida em `.part` e só renomeia depois de conferir tamanho e CRC, limpa nomes perigosos, nunca sobrescreve (cria `nome (2).ext`, a menos que se use `--sobrescrever`), recusa quando falta espaço e apaga parciais de envios interrompidos.
- "Digitar no computador" em Arquivos, no Editor e no visualizador de código (Chat e Terminal); "Enviar ao computador" em Arquivos.
- Terminal: comando `usb` (estado, `abrir`, `type <n>`, `type <arquivo>`, `send <arquivo>`); são 49 comandos. Os comandos abrem as mesmas telas de confirmação, nunca digitam direto.
- Testes no computador: tabelas dos três layouts e conversão de texto; quadros, CRC, ressincronização e a máquina de estados do envio com relógio simulado; e um teste ponta a ponta em que o código de envio do firmware conversa com o receptor Python real por um pipe, com quadros perdidos e corrompidos nos dois sentidos, nomes perigosos e cancelamento. Rodam no CI.

### Alterado

- O Início passou a ter Chat, Terminal, Arquivos, Editor, USB, Sistema e Configurações.
- As folhas de ações aceitam até 20 itens.
- O Web Flasher ganhou a seção "Receber arquivos da placa", com o download do receptor.

### Conhecidas / pendentes

- Nada desta versão foi validado na placa física ainda; a compilação no CI não prova o funcionamento. A troca do PHY, a enumeração no Windows, Linux e macOS, os relatórios HID e a porta CDC precisam do protocolo de teste da Fase 6 em [docs/VALIDATION.md](docs/VALIDATION.md).
- Enquanto o modo USB está ativo, o console serial e o Web Flasher não respondem (o ESP32-S3 tem um só PHY USB). Se o console não voltar depois de "Voltar ao modo console", desligue e ligue a placa.
- Os layouts seguem o Windows e o Linux; no macOS alguns símbolos podem sair diferentes.
- Textos para digitar vão até 64 KB; o envio é de um arquivo por vez.

## 0.6.0 — 2026-12-13

### Adicionado

- **Terminal** (app no Início, logo depois do Chat): interpretador de comandos próprio do firmware, com histórico de saída rolável, cores por tipo de mensagem, barra com a pasta atual, indicador de processamento e barra de progresso. Não é um shell de sistema operacional e não acessa o computador conectado.
- 48 comandos em seis módulos:
  - **sistema**: `help`, `clear`, `status`, `battery`, `mem`, `version`, `uptime`, `date`, `history`.
  - **rede**: `wifi` (sem argumento abre as configurações de Wi-Fi; `status`, `scan`, `list`, `connect`, `disconnect`), `ip`.
  - **arquivos**: `pwd`, `cd`, `ls`, `tree`, `cat`, `mkdir`, `touch`, `rm` (com confirmação; `-r` para pastas), `mv`, `cp`, `du`, `df`, `find`, `open`. Caminhos relativos à pasta atual, `~` é `/T-EMBED-AI`, nomes com espaço entre aspas. Pastas do sistema protegidas.
  - **apps**: `chat`, `files`, `editor`, `scripts`, `settings`, `system`.
  - **ia**: `ai <pergunta>` (sem texto liga o modo IA, em que tudo vai para a IA e `/comando` roda um comando), `explain`, `fix`, `refactor`, `optimize` e `review` sobre um arquivo, `log` (analisa um log; acima de 64 KB envia os últimos 32 KB), `organize` (a IA sugere como organizar uma pasta e quais comandos digitar), `new`, `provider`, `model`.
  - **código**: `blocks`, `view`, `save`, `edit`, `copy` e `change` sobre os blocos de código das respostas.
- Blocos de código das respostas numerados na sessão, com linguagem e nome de arquivo tirados da linha de abertura (```` ```python ola.py ````). Salvar pergunta nome e pasta (padrão por linguagem: `SCRIPTS/PYTHON`, `SCRIPTS/JAVASCRIPT`, `SCRIPTS/CPP`, `DOCUMENTS` ou `PROJECTS`) e nunca sobrescreve um arquivo: um nome repetido ganha " (2)".
- **Visualizador de código** com destaque de sintaxe, numeração e quebra de linhas, e as ações abrir no editor, salvar, copiar e pedir alteração.
- Chat: item **Blocos de código** no menu, com as mesmas ações.
- Menu do terminal (segurar): digitar comando, perguntar à IA, blocos de código, comandos rápidos, recentes, modo IA, abrir a pasta atual em Arquivos, nova sessão, limpar e ajuda.
- A sessão de IA do terminal é salva com as conversas (`Terminal · …`) e pode ser continuada no Chat; os comandos recentes ficam em `/T-EMBED-AI/CONFIG/terminal-history.txt`.
- Testes no computador para a extração de blocos de código, o separador de argumentos e a resolução de caminhos.

### Alterado

- O Início passou a ter Chat, Terminal, Arquivos, Editor, Sistema e Configurações.
- Cores de sintaxe e quebra de linhas de código foram centralizadas (`ui/CodeStyle`) e são as mesmas no editor e no visualizador.

### Conhecidas / pendentes

- Nada desta versão foi validado na placa física ainda; a compilação no CI não prova o funcionamento.
- "Enviar ao computador" e a execução de scripts chegam nas fases 6 (USB) e 7 (interpretadores).
- O terminal mostra até 160 entradas; as mais antigas saem da tela (a sessão de IA continua salva).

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
