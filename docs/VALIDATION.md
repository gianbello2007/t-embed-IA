# Plano de validação

## Executado no ambiente de desenvolvimento

| Verificação | Resultado |
| --- | --- |
| Estrutura nova do projeto | Criada |
| Auditoria de fontes oficiais | Concluída |
| Versão do PlatformIO/Core | Ausente inicialmente; build pendente de instalação |
| Instalação isolada do toolchain | Não concluída: o `curl.exe` do ambiente falhou ao adquirir credenciais TLS (`SEC_E_NO_CREDENTIALS`) ao buscar Python oficial. Nenhuma instalação global foi feita. |
| Compilação cruzada | Feita no GitHub Actions a cada push e pull request (o ambiente local de desenvolvimento não alcança o registro do PlatformIO) |
| Checagem estrutural | `node tools/check-project.mjs`, executada no CI a cada push e pull request |
| Testes de lógica no computador | `bash tests/host/run.sh` (teclado com previsão, encoder, buffer do editor, desfazer, busca, substituição, salvamento, diff com 400 casos aleatórios, destaque de sintaxe, conversor de TeX, blocos de código, argumentos e caminhos do terminal, tabelas de teclado USB e protocolo de envio), com AddressSanitizer e UBSan; executados no CI |
| Scripts (lógica e motores) | `tests/host/test_script_sandbox.cpp` (regras de caminho) e `tests/host/test_scripts.cpp`: MicroPython e QuickJS reais no computador, com saída, linha do erro, entrada, parada e tempo máximo não capturáveis, falta de memória, recursão, permissões de arquivos e LEDs, saída da pasta, imports, timers e Promises; executados no CI. Não substituem o teste na placa (Xtensa, pilha de 32 KB, PSRAM) |
| Hardware Lab (lógica) | `tests/host/test_lab.cpp`: codificação e decodificação de IR (NEC, NEC estendido, Samsung32, Sony 12/15/20 bits) com distorção típica de receptor e quadros corrompidos, quadros do PN532 (checksums, ACK, versão, cartões com UID de 4 e 7 bytes, tipo provável), palavra de frequência e RSSI do CC1101, veredito da sonda nRF24, decodificação do BQ25896/BQ27220, gerador de tons (frequência, volume, fades, varredura, escala), medidor de nível e padrão do teste do MicroSD; executados no CI. Não substituem o teste na placa |
| Estabilidade e energia (lógica) | `tests/host/test_health.cpp`: registro de boot (lixo da RTC após ligar, checksum, ligar do zero), três falhas seguidas levando ao modo de segurança, reinício normal saindo dele, sessão estável zerando a contagem, níveis de memória, rotação do log, estágios da tela (escurecer, desligar, desligados, desligar antes de escurecer), CPU por estágio e o relatório de diagnóstico (conteúdo, variações, corte seguro em todos os tamanhos de buffer sem quebrar UTF-8); executados no CI. Não substituem o teste na placa |
| Aplicativo do celular (lógica) | `tests/host/test_phone.cpp`: tela compactada (quadros reais e aleatórios, dados estragados) e uma sessão com arquivos, continuação e pedidos inválidos. `android/protocol`: o cliente do aplicativo contra o firmware no simulador, por TCP no lugar do Bluetooth, com o Wi-Fi cifrado real e quedas no meio dos arquivos. `android/tools/walk.py`: o aplicativo usado num Android emulado, com os mesmos controles e arquivos. Não substitui o Bluetooth de verdade |
| Envio USB ponta a ponta (lógica) | `tests/host/test_transfer.py`: o código de envio do firmware contra o receptor Python real por um pipe, com quadros perdidos e corrompidos, nomes perigosos e cancelamento; executado no CI. Não substitui o teste com o cabo |
| Teste físico | Pendente: não há placa conectada a esta sessão |

Uma compilação sem erros não é considerada prova de funcionamento no dispositivo.

## Protocolo de teste físico da Fase 1

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Boot | Energize pela bateria e USB | UI abre sem reinicializações repetidas |
| Display | Observe splash e quatro painéis | imagem horizontal sem artefatos |
| Backlight | Ligue/desligue e observe 12/16 de brilho | brilho discreto e sem PWM visível |
| Encoder | Gire lentamente e rápido; depois dê 20 cliques isolados, devagar, num sentido só; por fim aperte o encoder 10 vezes parado | seleção previsível; cada clique move exatamente um item, sem voltar nem pular (também com o encoder gasto); apertar abre o item sem mover a seleção antes |
| Botões | clique e pressione por >700 ms | retorno ao launcher conforme rodapé |
| LEDs | Observe após boot com/sem MicroSD | verde se SD montou, âmbar se não montou |
| MicroSD | Insira cartão e reinicie | diretórios criados e capacidade exibida |
| I2C | Abra Hardware e acompanhe Serial | endereços instalados são reportados corretamente |
| Segurança de energia | Meça/observe carga por 5 min | sem escrita de registradores BQ nesta versão |
| Bateria | Abra `Bateria` com e sem USB; rode `battery` no console | percentual e tensão plausíveis (3,3 a 4,2 V); corrente positiva com USB, negativa sem |
| Wi-Fi: provisionamento | Web Flasher → Configurar Wi-Fi com uma rede real | console responde `OK rede salva` e, em até 20 s, `Wi-Fi: conectado` |
| Wi-Fi: persistência | Reinicie a placa | reconecta sozinha sem novo envio |
| Wi-Fi: reconexão | Desligue o roteador por 1 min e religue | a tela passa por `Conectando`, `Aguardando`/`Procurando` e volta a `Conectado`; `LOGS/system.log` registra a queda com o motivo |
| Wi-Fi: diagnóstico | Configurações → Wi-Fi → Diagnóstico, com a rede certa e depois com uma senha errada | rede salva com sinal, canal e segurança; com a senha errada, 4 tentativas, "Última falha" com o motivo e a dica "O roteador recusou a senha"; `wifi diag` no console mostra o mesmo |
| Wi-Fi: rede de 5 GHz | Salve uma rede só de 5 GHz | Diagnóstico: "Rede salva: não apareceu" e a dica de ligar a banda de 2,4 GHz |
| Wi-Fi: busca (rc.7) | Configurações → Wi-Fi → Diagnóstico depois de ligar | "Última busca" termina em poucos segundos (antes passava de 6 s); nenhuma linha "Driver recusou" |
| Wi-Fi: teste isolado | Web Flasher → Gravar teste de Wi-Fi, depois "Ver resultado do teste de Wi-Fi" | a rede salva continua lá; resumo com as duas buscas, a rede salva, as formas de conexão e a internet; conectado: HTTPS `api.anthropic.com` com resposta 401; LEDs verdes |
| HTTPS: Gemini e Claude | Com o Wi-Fi conectado, uma pergunta no Chat com cada provedor e um Ditado | resposta chega; nenhum "certificado do servidor não reconhecido"; se falhar, a tela mostra um motivo curto e o log serial a linha "HTTPS: … falhou" com o código e a memória |
| Wi-Fi: estabilidade | Deixe a placa conectada 30 min com a tela ligada, usando o chat de vez em quando | nenhuma queda (`status` no terminal não mostra quedas); com a tela desligada, quedas raras e reconexão sozinha |
| Wi-Fi: busca | Na tela `Rede`, pressione o encoder | lista de redes ordenada por sinal, rede atual em verde |
| Console | Envie `help` e `status` a 115200 baud | respostas `OK`; a senha nunca aparece |
| Tela sem piscar | Fique 30 s em `Sistema` | atualização a cada segundo sem flicker |

## Protocolo de teste físico da Fase 2

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Abertura | Ligue a placa | o mascote entra andando, aparece "T-Embed AI" e, em seguida, a saudação com a fileira de apps |
| Cores | Olhe o mascote e o app selecionado | laranja terracota sobre fundo quase preto, nunca azul; se trocadas, Tela → "Trocar vermelho e azul" resolve e persiste após reiniciar |
| Fontes | Abra Sistema e Configurações | texto suave, acentos corretos (ç, ã, é) |
| Carrossel | Gire o encoder devagar e rápido no Início | um app por passo, o botão selecionado abre com o nome, animação contínua; sensibilidade ajustável em Entrada |
| Transições | Abra e feche apps | deslizamento contínuo sem rasgos, riscos nem piscadas; com riscos, Tela → "Velocidade da tela" → 40 MHz |
| Voltar | Clique e segure o botão de usuário em telas internas | clique volta um nível; segurar volta ao Início |
| Escrever | Chat → Nova conversa; escreva "Como funciona um foguete de água?" sem pôr acentos, aceitando as palavras sugeridas à esquerda | as sugestões aparecem sem atraso; "agua" vira "água"; clicar rápido depois de girar sempre digita; segurar → Enviar manda a mensagem |
| Desfazer | Aceite uma palavra errada e clique o botão de usuário | a palavra sai inteira e volta o que estava digitado |
| Teclado em grade | Configurações → Wi-Fi → rede → senha | clique abre a linha, outro clique digita; Shift, categorias, cursor, apagar e OK funcionam; senha aparece só como pontos |
| Wi-Fi pela placa | Conecte a uma rede real pelo teclado | toast de conexão e ícone de sinal na barra de status |
| Relógio | Com Wi-Fi, aguarde até 30 s | hora local correta conforme o fuso escolhido |
| Brilho e escurecer | Ajuste o brilho; aguarde o tempo de tela | brilho muda na hora; a tela escurece e o primeiro toque só acorda |
| Persistência | Mude brilho, fuso e LEDs e reinicie | valores mantidos |

## Protocolo de teste físico da Fase 3

Pré-requisitos: Wi-Fi configurado, MicroSD inserido e ao menos uma chave de API (Anthropic e/ou Google).

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Chave pelo console | `ai key claude "…"` e `ai status` | `OK chave salva`; o status mostra só `…` e os 4 últimos caracteres |
| Chave pelo Web Flasher | painel Configurar IA → Salvar chave | `placa › OK chave salva` no registro; a chave não aparece no registro |
| Chave pela placa | Configurações → Inteligência artificial → Chave → digitar → OK; depois "Testar chave" | toast "Chave válida · N modelos" |
| Sem Wi-Fi ou sem chave | desligue o Wi-Fi ou apague a chave e envie uma mensagem | mensagem de erro clara; nenhuma resposta inventada |
| Streaming Claude | nova conversa → "Explique a fórmula de Bhaskara com um exemplo" | o texto aparece aos poucos; fórmula legível (√, ±, frações); cabeçalho com modelo e tokens |
| Streaming Gemini | troque o provedor no menu e repita | mesmo critério |
| Markdown | peça "uma tabela comparando 3 linguagens e um trecho de código em Python" | tabela alinhada em fonte mono; código com fundo; sem quadrados no lugar de caracteres |
| Cancelar | clique o botão de usuário durante uma resposta longa | "Cancelado" em até 2 s; a conversa continua utilizável |
| Sair e voltar | saia do chat no meio da resposta e entre de novo | a resposta continua e termina normalmente |
| Histórico | reinicie a placa e abra a conversa | mensagens e respostas iguais às anteriores; arquivo em `/T-EMBED-AI/CHATS/` |
| Continuidade | pergunte "e se o delta for negativo?" na mesma conversa | a resposta usa o contexto anterior |
| Anexo de imagem | menu → Anexar → escolha um `.jpg` do MicroSD → pergunte o que há na imagem | resposta descreve a imagem |
| Anexo de texto | anexe um `.txt` ou `.py` | resposta usa o conteúdo do arquivo |
| Ditado | menu → Ditar → fale 5 s → parar | texto transcrito aparece no teclado para revisão |
| Troca de modelo | Configurações → Inteligência artificial → Modelo do Claude → Buscar modelos da conta | lista da conta aparece; o modelo escolhido aparece no cabeçalho da próxima resposta |
| Memória | 10 trocas seguidas numa conversa; depois `status` no console | sem reinício; PSRAM livre estável |

## Protocolo de teste físico da Fase 4

Pré-requisitos: MicroSD inserido; para os itens de IA, Wi-Fi e uma chave configurados.

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Navegar | Arquivos → entre em `T-EMBED-AI` → `..` | lista correta, espaço livre no cabeçalho, ícones por tipo |
| Ordenar | ações da pasta → Ordenar (três vezes) | ordem muda entre nome, tamanho e data |
| Nova pasta e renomear | Nova pasta "teste" → segurar → Renomear para "teste2" | nomes atualizados; nome inválido (`a/b`) recusado |
| Copiar pasta | copie uma pasta com vários arquivos e cole em outra | cartão de progresso; conteúdo idêntico; contagem em Propriedades igual |
| Cancelar | copie uma pasta grande e clique o botão de usuário | "Cancelado"; nenhuma pasta parcial esquecida além do que já foi copiado |
| Proteção | segure em `T-EMBED-AI/CHATS` | sem Renomear, Recortar nem Apagar |
| Apagar | apague a pasta de teste | pede confirmação; some da lista |
| Buscar | Buscar nesta pasta → "py" na raiz | resultados com caminho; clicar leva ao arquivo |
| Remontar | retire o cartão, clique na tela de cartão ausente, recoloque | lista volta sem reiniciar |
| Editor novo | Editor → Novo script Python → edite a linha → Salvar | arquivo em `SCRIPTS/PYTHON`; reabrir mostra o texto; destaque colorido |
| Arquivo grande | abra um texto de 1 a 5 MB | abre sem travar; rolagem fluida; "Informações" mostra linhas e tamanho |
| CRLF | edite e salve um `.txt` criado no Windows | terminações CRLF preservadas (conferir no PC) |
| Desfazer e buscar | apague 3 linhas, desfaça; busque uma palavra; substitua no arquivo | conteúdo restaurado; ocorrências trocadas de uma vez e desfeitas em um passo |
| Queda de energia | salve um arquivo grande e desligue a placa durante "Salvando" | ao ligar, o arquivo está inteiro (versão antiga ou nova), nunca truncado |
| IA no editor | em um `.py`, menu → Pedir alteração à IA → "adicione tratamento de erro" | revisão com linhas vermelhas e verdes e notas; Aplicar muda o buffer; Desfazer volta |
| Salvar proposta | na revisão, Salvar como novo arquivo | `nome-ia.py` criado ao lado; original intacto |
| Analisar no chat | menu → Analisar no chat | conversa nova com o arquivo anexado |
| Resposta em segundo plano | envie uma pergunta no chat e vá para Arquivos | toast "Resposta do chat pronta"; resposta salva na conversa |

## Protocolo de teste físico da Fase 5

Pré-requisitos: MicroSD inserido; para os itens de IA, Wi-Fi e uma chave configurados.

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Abrir | Início → Terminal | mensagem de boas-vindas; barra inferior com `~ $` |
| Ajuda | `help`, depois `help mv` | lista por módulo; uso e descrição do `mv` |
| Sistema | `status`, `mem`, `battery`, `date` | valores reais (sem bateria: aviso claro) |
| Navegar | `cd SCRIPTS`, `ls`, `cd ..`, `tree` | barra inferior acompanha a pasta; árvore com linhas de caixa |
| Arquivos | `mkdir teste`, `touch teste/a.txt`, `mv teste/a.txt teste/b.txt`, `cat teste/b.txt` | cada passo confirma; `cat` mostra "(vazio)" |
| Apagar | `rm -r teste` | pede confirmação; apaga com progresso |
| Proteção | `rm -r ~/CHATS` | recusado: pasta do sistema |
| Copiar | `cp ~/DOCUMENTS ~/BACKUPS` | progresso; botão de usuário cancela |
| Wi-Fi | `wifi scan`; depois `wifi` | lista de redes; `wifi` abre a página de Wi-Fi das Configurações |
| IA | `ai crie um script python ola.py que imprime a hora` | resposta em streaming; linha `[1] ola.py · N linhas` |
| Salvar bloco | `save 1` → OK no nome → escolher a pasta | arquivo em `SCRIPTS/PYTHON/ola.py`; repetir cria `ola (2).py` |
| Editar bloco | `edit 1` | abre o editor com o código |
| Ver bloco | segurar → Blocos de código → [1] | visualizador colorido; clique mostra as ações |
| Copiar bloco | `copy 1`, abrir um arquivo no editor → Linha → Colar | linhas coladas abaixo do cursor |
| Alterar bloco | `change 1 use f-strings` | nova resposta com `[2]` |
| Arquivo para a IA | `explain ~/SCRIPTS/PYTHON/ola.py`; `review` e `fix` no mesmo arquivo | respostas sobre o conteúdo; `fix` devolve um bloco novo |
| Modo IA | `ai` sem texto; perguntar algo; `/ls`; `sair` | perguntas vão para a IA; `/ls` roda o comando; `sair` volta |
| Segundo plano | perguntar algo e voltar ao Início | toast "Resposta do terminal pronta"; resposta no terminal ao voltar |
| Histórico | reiniciar a placa; segurar → Recentes | comandos anteriores listados; a sessão aparece no Chat como "Terminal · …" |

<a id="fase-6-usb"></a>
## Protocolo de teste físico da Fase 6

Pré-requisitos: computador com Windows ou Linux (macOS é um teste extra), um editor de texto aberto, Python 3 com `pip install pyserial` e o `tembed_receiver.py`. Anote o sistema e o layout de teclado do computador.

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Console no boot | ligar a placa com o cabo; abrir o Web Flasher → Ver status da IA | o console responde (modo console) |
| Ativar | Início → USB → Ativar modo USB | toast "Modo USB ativo"; o computador reconhece um teclado e uma porta serial `T-Embed AI` (VID 303A, PID 4005); o cabeçalho mostra "Conectado ao computador" |
| Console desligado | com o modo USB ativo, tentar o Web Flasher | não conecta (esperado) |
| Tecla avulsa | Teclas e atalhos → Enter, Tab, Ctrl+A no editor do computador | cada tecla sai uma vez, só quando escolhida |
| ABNT2 | layout ABNT2 no computador e na placa; Digitar texto → `Atenção: você já viu o ônibus à noite? /\|[]{};:'"~^` → Digitar agora | texto idêntico no editor do computador |
| US internacional | trocar os dois layouts para US internacional; repetir | texto idêntico; aspas e acentos corretos |
| US | layout US; repetir | acentos e ç pulados; a prévia avisou quantos e quais |
| Layout errado | placa ABNT2, computador US; digitar `ç;/` | saída diferente (esperado): confirma que o layout precisa coincidir |
| Prévia | Digitar arquivo → um `.py` com tabs e várias linhas | prévia mostra linhas, caracteres, tempo e o aviso de Enter; nada é digitado antes de "Digitar agora" |
| Contagem | Digitar agora e apertar o botão antes de 3 s | nada é digitado; toast "Cancelado antes de digitar" |
| Pausa e velocidade | durante a digitação: clicar, esperar, clicar; girar | pausa e continua sem perder letras; a velocidade muda na hora |
| Cancelar | botão durante a digitação | para na hora; nenhuma tecla fica presa (Shift/Ctrl soltos) |
| Sem Enter final | digitar um texto que termina com quebra de linha num terminal | o comando fica na linha, sem executar |
| Quebra de linha | opção Shift+Enter num chat; opção espaço | sem envio de mensagens por quebra; linhas viram espaços |
| Recuo | Python indentado num editor que indenta sozinho, com "Recuo: remover" | indentação não duplicada |
| Caps Lock | ligar Caps Lock no computador | o cabeçalho e a prévia mostram CAPS |
| Cabo | tirar o cabo durante a digitação, recolocar | estado "Aguardando o computador"; continua depois |
| Velocidades | digitar 2 KB em cada velocidade | anotar a maior velocidade sem perda de teclas |
| Receptor | `python tembed_receiver.py --pasta Recebidos` | "Conectado a T-Embed AI"; na placa, o pill "receptor" |
| Enviar | Arquivos → um arquivo de ~1 MB → Enviar ao computador | progresso e velocidade; "Salvo no computador"; arquivo idêntico (compare o hash) |
| Repetido | enviar o mesmo arquivo de novo | salvo como `nome (2).ext` |
| Cancelar envio | botão no meio do envio | receptor mostra "cancelado na placa" e não deixa `.part` |
| Receptor fechado | fechar o receptor no meio do envio | a placa falha com motivo claro em até ~10 s; nada fica no computador |
| Sem receptor | enviar sem o receptor aberto | "Aguardando o receptor"; nada é gravado |
| Grande | enviar um arquivo de 50 MB | conclui; anotar a velocidade média |
| Voltar | USB → Voltar ao modo console | a placa reinicia; o Web Flasher volta a falar com ela. Se não voltar, anotar e desligar/ligar |
| Terminal | `usb`, `usb type 1` (com um bloco), `usb send ~/DOCUMENTS/x.txt` | estado correto; abrem as mesmas telas de confirmação |

## Protocolo de teste físico da Fase 7

Pré-requisitos: MicroSD inserido e Início → Scripts → Instalar exemplos.

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Versões | Scripts → Sobre e limites | mostra MicroPython 1.29.0 e QuickJS-ng 0.18.0 |
| Olá Python | Executar script… → PYTHON/ola.py → Executar agora; digitar um nome | pergunta pelo teclado, mostra o nome e a tabuada; "Concluído em" com tempo e memória |
| Olá JS | JAVASCRIPT/ola.js | idem; o objeto aparece em JSON |
| Confirmação | abrir qualquer script e apertar o botão | volta sem executar nada |
| Erro com linha | criar `erro.py` com `x = 1` e `y = x / 0` na linha 2 → Executar | "Erro na linha 2", ZeroDivisionError em vermelho; Abrir no editor vai à linha 2 |
| IA corrige | no resultado do erro: Pedir à IA para corrigir | o editor abre com a proposta como diferença; nada é salvo sem aplicar |
| Parar | `while True: pass` → Executar → clicar | "Parado" em menos de 1 s; a interface continua respondendo durante a execução |
| Parar com except | `while True:` / `try: time.sleep(10)` / `except BaseException: pass` → Executar → clicar | para do mesmo jeito |
| Tempo máximo | Tempo máximo 10 s; laço infinito | "Tempo máximo atingido" perto de 10 s |
| Memória | Memória 256 KB; `x=[]` / `while True: x.append(bytearray(10000))` | MemoryError, sem reiniciar a placa |
| Recursão | `def f(n): return f(n+1)` / `f(0)` em Python e `function f(){return f()} f()` em JS | erro de recursão; a placa não reinicia |
| Arquivos negados | `arquivos.py` com Arquivos: ler a pasta | OSError de permissão; nada criado no cartão |
| Arquivos | `arquivos.py` e `arquivos.js` com "ler e gravar na pasta", duas vezes | contador sobe; `contador.json` e `diario.txt` só na pasta do script |
| Fora da pasta | `open('/T-EMBED-AI/CONFIG/ai.json').read()` | OSError; configurações intactas |
| LEDs | `leds_arco_iris.py` sem e com LEDs permitidos | sem: erro de permissão; com: arco-íris, e no fim os LEDs voltam ao estado normal |
| Async | `async.js` | contagem 3, 2, 1 e "pronto" com o número de ticks |
| Primos | `primos.py` com 50000 | anotar o tempo |
| Editor | abrir um `.py`, mudar uma linha sem salvar → Executar | roda o texto da tela; "Voltar ao editor" volta com a alteração intacta |
| Terminal | `run ~/SCRIPTS/PYTHON/ola.py`, `py ola.py` (na pasta), `ai` pedindo um script Python → `run 1` | abrem a confirmação; o bloco da IA aparece como "Gerado pela IA" |
| Chat | pedir um script JS no chat → Blocos de código → Executar | confirmação com o aviso de código da IA |
| Saída | Salvar saída no MicroSD; Copiar saída e colar no editor | `<nome>-saida.txt` na pasta; texto colado igual ao console |
| Sair rodando | executar laço infinito e sair da tela com o botão | o script para; outro script roda logo depois |
| Memória livre | Sistema antes e depois de 10 execuções | PSRAM e RAM interna voltam ao mesmo nível |

## Protocolo de teste físico da Fase 8

Abra Início → Hardware Lab (ou `lab` no terminal).

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Display: cores | Display → Cores sólidas, girar pelas 9 | cores corretas e uniformes; preto sem brilho nas bordas |
| Display: pixels | Pixels e bordas, as 4 variações | xadrez sem moiré forte; a borda vermelha aparece inteira nos quatro lados |
| Display: orientação | Orientação | texto na horizontal; cantos coral (sup. esq.), verde (sup. dir.), azul (inf. esq.), amarelo (inf. dir.) |
| Display: brilho | Brilho, girar de 1 a 16 e apertar | brilho muda em 16 passos; ao sair volta ao valor das Configurações |
| Display: FPS | Movimento e FPS por 10 s | animação contínua; anotar os quadros por segundo |
| Encoder | Encoder e botões: 20 passos em cada sentido, 5 cliques, 2 pressões longas, 3 voltar | contadores batem com o que foi feito; segurar voltar sai |
| LEDs | LEDs RGB → Um por vez | o LED aceso acompanha o número na tela (ordem 1 a 8); cores puras corretas; ao sair, os LEDs voltam ao estado normal |
| Microfone | Microfone: falar a 20 cm por 3 s e ficar em silêncio | pico entre -30 e -3 dBFS, ruído de fundo pelo menos 20 dB abaixo do RMS, sem cortes; "Ouvir" reproduz a voz |
| Microfone: WAV | Salvar WAV no MicroSD e abrir no PC | arquivo toca, 16 kHz mono |
| Alto-falante | Volume 30%: tons de 440 Hz e 1 kHz, varredura, escala | som limpo, sem estalos no início e no fim; volume muda com o ajuste |
| NFC | NFC: aproximar um cartão de transporte/crachá e uma etiqueta NTAG | versão do PN532 aparece; UID e tipo plausíveis; mesmo UID a cada leitura |
| NFC: reset | NFC → apertar | o PN532 reinicia e volta a ler |
| CC1101: identificação | CC1101 | "respondeu · versão 0x14" (ou 0x04/0x17) e estado "ocioso" |
| CC1101: nível de RF | Faixa 433,92 MHz → Medir; apertar um controle de portão/alarme seu perto da placa | o nível sobe enquanto o botão está apertado; o pico registra |
| CC1101: sem TX | Com um SDR ou outro receptor, observar 433 MHz durante todo o teste | nenhuma transmissão vinda da placa |
| nRF24 | nRF24 → apertar → Sondar agora (com e sem o módulo, se houver) | sem módulo: "Nenhum módulo"; com módulo: valores padrão (CONFIG 0x08, SETUP_AW 0x03) e "respondeu e foi inicializado" |
| IR: receber | Infravermelho: apertar botões de 2 ou 3 controles (TV, ar-condicionado) | NEC/Samsung/Sony decodificados com endereço e comando estáveis; outros mostram os pulsos |
| IR: reenviar | Com o código de um aparelho seu: apertar → Reenviar → Enviar uma vez | o aparelho responde ao comando |
| Bateria | Bateria com e sem USB | valores plausíveis; corrente e "Entrada" mudam ao ligar o USB; sem falhas do carregador |
| MicroSD | MicroSD → Testar gravação e leitura | "dados conferem"; anotar KB/s de gravação e leitura; o arquivo de teste some de `TEMP` |
| MicroSD: pastas | Apagar uma pasta vazia do sistema no PC, voltar e "Criar pastas que faltam" | 16 de 16 |
| Sair de cada seção | Sair de cada tela com o botão voltar | microfone, alto-falante, campo NFC, receptor CC1101 e IR desligados (PSRAM volta ao nível de antes em Sistema) |

## Agente no Chat

Repita com o Claude e com o Gemini. Precisa de Wi-Fi, chave e MicroSD.

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| LEDs e som | "Pisque os LEDs de verde por 10 segundos e toque uma melodia de vitória" | os dois acontecem, a lista de ações aparece na conversa, os LEDs voltam ao normal sozinhos |
| Ajustes | "Baixe o brilho para 30% e o volume para 40%" | os valores mudam e continuam assim em Configurações |
| Timer | "Me avise em 1 minuto para olhar o forno"; saia do Chat e deixe a tela desligar | no horário, a tela acende, toca, os LEDs piscam e o texto aparece; "Mais 5 min" adia |
| Lembrete depois de desligar | Crie um lembrete para dali a 5 min, desligue a placa e ligue antes da hora | o lembrete continua no app Lembretes e toca (depois de a placa acertar a hora pelo Wi-Fi) |
| Confirmação | "Calcule em Python os 20 primeiros números primos" | a placa mostra o pedido e o código; "Fazer" roda e a resposta traz o resultado certo |
| Recusa | Peça para apagar um arquivo e escolha "Cancelar" | o arquivo continua lá e a IA diz que não apagou |
| Arquivos | "Escreva um resumo disso em um arquivo e depois leia de volta" | o arquivo aparece em Arquivos com o texto |
| Memória | "Lembre que prefiro respostas curtas"; abra uma conversa nova e pergunte o que ela sabe | a memória aparece na conversa nova; "esqueça isso" apaga |
| NFC | "Que cartão é este?" e aproxime um cartão | identificador e tipo iguais aos do Hardware Lab |
| Web | "Qual foi a notícia de hoje sobre o ESP32?" | resposta com fontes; no Gemini sem plano pago, um aviso claro de que a pesquisa não está disponível |
| Interromper | Aperte o botão de usuário no meio de uma ação longa (cartão NFC, por exemplo) | a ação para e a conversa continua utilizável |
| Desligar | Configurações → IA → "Agir no aparelho" desligado, e repita o primeiro teste | a IA só responde em texto e nada muda na placa |

### No computador

Precisa do Windows com o T-Embed PC da mesma versão aberto e do cabo USB.

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Ligar | Com o modo USB desligado, "abra o Chrome e pesquise receita de pão" | a placa pergunta se liga ao computador; "Fazer" liga e a busca abre no Chrome |
| Sem o programa | Feche o T-Embed PC e repita | a placa pede para abri-lo; ao abrir, o pedido continua sozinho |
| Ver a tela | Deixe uma mensagem de erro na tela e pergunte "que erro é este?" | a placa pede confirmação; a resposta fala do que está na tela. Anote o tempo |
| Recusar | Repita e escolha "Cancelar" | nada é enviado e a IA diz que não viu a tela |
| Texto copiado | Copie um parágrafo e peça "resuma o que eu copiei" | confirmação e resumo certo |
| Colar | Com o Bloco de Notas na frente, "escreva aqui um e-mail pedindo mais prazo" | a placa mostra o texto inteiro; "Fazer" cola com acentos e quebras de linha |
| Salvar | "Faça uma planilha com estes gastos e salve no computador" | arquivo novo em `Documentos\T-Embed AI`; repetir cria outro, sem trocar o primeiro |
| Tirar o cabo | Puxe o cabo durante um pedido | a ação falha com o motivo e a conversa continua utilizável |

### No Bate-papo

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Ação simples | "Acenda os LEDs de azul por dez segundos" | os LEDs acendem e o Gemini conta que fez, em voz alta |
| Confirmação | "Apague o arquivo tal" e escolha "Cancelar" | a pergunta aparece na tela; o arquivo fica e ele diz que não apagou |
| Cancelar | "Que cartão é este?" e aperte o botão sem aproximar nada | só a ação para; ele responde e volta a ouvir |
| Computador | Com o T-Embed PC aberto, "abra o YouTube no computador" e "que erro é este na minha tela?" | a página abre; ele descreve o que está na tela |
| Sem plano pago | Conta gratuita do Gemini, com "Pesquisar na web" ligado | a conversa funciona mesmo assim |

## Celular

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Memória | Ligue o Bluetooth com o Wi-Fi conectado e use o Chat | a IA responde; `LOGS/system.log` mostra a memória interna antes e depois |
| Parear | Conectar no aplicativo com o app Celular aberto | o código aparece grande na placa; conecta depois de digitado |
| Código errado | Digite outro número | não conecta, e a placa diz que o código não conferiu |
| Fora do app | Tente parear um segundo celular com a placa no Início | a placa recusa e manda abrir o app Celular |
| Voltar sozinho | Desligue e ligue a placa | o aplicativo conecta sem tocar em nada |
| Controle | Gire rápido 20 passos no aplicativo | a seleção anda 20 passos |
| Tela | Abra o Chat e role uma resposta longa | a imagem acompanha sem acumular atraso |
| Texto | "Ação, coração e 😀" no teclado do celular | os acentos chegam certos |
| Arquivo sem Wi-Fi | Envie 1 MB com o Wi-Fi da placa desligado | chega igual; anote a velocidade |
| Arquivo com Wi-Fi | Envie 20 MB na mesma rede | aparece "Wi-Fi" no andamento; chega igual |
| Queda | Afaste-se no meio de um envio e volte | "Reconectando…" e continua de onde parou |
| Desligar | Desligue o Bluetooth no app Celular | a memória volta; o aplicativo mostra "Esperando o T-Embed" |

## Protocolo de teste físico da Fase 9

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Boot normal | Desligue e ligue | Sistema → Último reinício "ligada", Modo de segurança "não"; `LOGS/system.log` ganha uma linha "início v1.1.0-rc.10" |
| Reinício pelo sistema | Sistema → Reiniciar (apertar duas vezes) | volta ao Início; Último reinício "reinício pelo sistema" |
| Relatório | Sistema → Salvar relatório de diagnóstico; `diag` no terminal; `diag` no console serial | arquivo em `LOGS/diagnostico-….txt` com as seções Inicialização, Memória, Tela, MicroSD, Energia, Rede e IA, Barramentos; sem senha, chave, nome de rede ou MAC |
| Pilhas | No relatório, após usar Chat, um script e o USB | nenhuma tarefa com menos de 1024 B de pilha livre (anotar os valores) |
| Escurecer | Configurações → Tela: Escurecer após 15 s; esperar | a tela escurece em 15 s; o primeiro toque só acende, não age no app |
| Desligar a tela | Desligar a tela após 1 min; esperar | backlight apaga, LEDs apagam; um toque acende a tela no mesmo lugar, sem lixo na imagem |
| CPU a 80 MHz | Com a tela desligada por 1 min, acordar e ver Sistema → Chip | volta a 240 MHz; Wi-Fi continua conectado; uma pergunta ao Chat funciona |
| Resposta com a tela desligada | Pergunte algo longo no Chat e deixe a tela desligar | ao acordar, a resposta está completa e salva |
| Tela segura acordada | Digitar no computador (USB) ou rodar `primos.py` por mais de 1 min com "Desligar após 1 min" | a tela não desliga enquanto a tarefa roda |
| Consumo | Medidor USB ou Lab → Bateria (corrente média) com a tela ligada, escurecida e desligada | anotar os três valores; desligada deve ser bem menor que ligada |
| CC1101 dormindo | Relatório → Barramentos | "CC1101: respondeu e está em repouso (SPWD)" |
| Watchdog | Teste de bancada opcional: nenhum caminho normal trava o laço; se a placa reiniciar sozinha, salvar o relatório logo depois | Último reinício e "Sessão anterior" mostram onde estava |
| Memória ao longo do uso | 30 min alternando Chat, Arquivos, Editor e Lab; depois Sistema | memória interna mínima acima de 24 KB; nenhum aviso de memória baixa |

## Critérios de aceitação (seção 24 da especificação)

"Código" = implementado e compilando no CI; "computador" = coberto por testes no computador; "placa" = só a placa confirma. Nenhum item foi confirmado na placa ainda.

| Área | Critério | Estado | Como confirmar na placa |
| --- | --- | --- | --- |
| Sistema | Inicialização confiável | código + computador (modo de segurança, registro de boot) | Fases 1 e 9 |
| Sistema | Navegação, encoder, botões | código | Fases 1, 2 e Lab → Encoder |
| Sistema | Gerenciamento de memória | código (PSRAM para buffers, monitor, relatório de memória no CI) | Fase 9: Memória ao longo do uso |
| Sistema | Ausência de bloqueios prolongados | código (tarefas para rede, USB e scripts; jobs em fatias; watchdog de 30 s) | Fase 9 e uso normal |
| Interface | Resolução, adaptação ao display, animações, rolagem, teclado, indicadores | código | Fase 2 e Lab → Display |
| IA | Requisições reais, autenticação, respostas, streaming, histórico, erros, anexos | código (Claude e Gemini) | Fase 3 com chaves reais |
| Arquivos | Leitura, escrita, edição, salvamento, navegação, recuperação de erros | código + computador (buffer do editor, diário) | Fase 4 |
| USB | HID e transferência CDC | código + computador (protocolo ponta a ponta) | Fase 6 em Windows e Linux |
| Interpretadores | Execução real, saída, erros, controle de recursos | código + computador (MicroPython e QuickJS reais) | Fase 7 |
| Hardware | Inicialização dos periféricos, sem conflito de barramento, diagnóstico, pinagem, energia | código + computador (lógica do Lab) | Fase 8 (Lab) e Fase 9 (energia) |

O roteiro em ordem para uma sessão de testes está em [TEST_PLAN.md](TEST_PLAN.md).

## Bloqueadores antes da próxima fase

- Confirmar revisão física e a presença ou ausência de nRF24L01.
- Executar a compilação e corrigir qualquer incompatibilidade do pacote Arduino instalado.
- Executar o protocolo físico acima e registrar resultados reais.
- Executar o protocolo da Fase 3 com chaves reais e registrar tempos até o primeiro token e consumo de memória.
- Executar o protocolo da Fase 4 e medir o tempo de abertura de um arquivo de 5 MB e a velocidade de cópia no cartão.
- Executar o protocolo da Fase 5.
- Executar o protocolo da Fase 6 em Windows e Linux, e registrar se o console volta sem desligar a placa.
- Executar o protocolo da Fase 7 e anotar o tempo do `primos.py` e a profundidade de recursão alcançada com a pilha de 32 KB.
- Executar o protocolo da Fase 8 e anotar os quadros por segundo do display, as velocidades do MicroSD, a versão do CC1101 e se o nRF24 existe na unidade.
- Executar o protocolo da Fase 9 e anotar o consumo com a tela ligada, escurecida e desligada, a folga de pilha de cada tarefa e a memória interna mínima depois de 30 min de uso.
- Decidir, depois da validação, se a criptografia de flash/NVS será ativada (irreversível; ver ARCHITECTURE.md).
