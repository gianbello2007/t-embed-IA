# Plano de teste na placa

Roteiro para a primeira sessão de testes da versão 1.1.0-rc.10 na LILYGO T-Embed CC1101 Plus. Ele segue a ordem que mais economiza tempo: primeiro o que impede o resto (gravar, tela, entrada, cartão), depois rede e IA, depois USB, scripts, Hardware Lab e, por fim, energia e estabilidade, que precisam da placa ligada por mais tempo.

Os detalhes de cada teste (procedimento e critério) estão nas tabelas por fase de [VALIDATION.md](VALIDATION.md). Este arquivo diz **o que fazer em que ordem** e **o que anotar**.

## Antes de começar

| Item | Para quê |
| --- | --- |
| Cabo USB-C de dados (não só de carga) | gravar, console, USB HID e envio de arquivos |
| Computador com Chrome ou Edge | Web Flasher (https://gianbello2007.github.io/t-embed-IA/) |
| MicroSD de até 32 GB em FAT32 | arquivos, conversas, scripts, logs |
| Rede Wi-Fi de 2,4 GHz | IA e relógio |
| Chave da API do Claude e/ou do Google (Gemini), **com limite de gasto** | Chat, Terminal, ditado |
| Opcional: cartão NFC ou etiqueta NTAG, controle remoto IR, controle de portão de 433 MHz seu, medidor de corrente USB | testes do Hardware Lab e consumo |

Os testes de rádio só recebem. Nenhum teste transmite sem você confirmar na tela, e o CC1101 não tem caminho de transmissão no firmware.

## Rodada 1: gravar e ligar (10 min)

1. Web Flasher → deixe **Instalação limpa** marcada → **Gravar imagem oficial**. Se a placa não aparecer, segure BOOT, aperte RESET, solte BOOT e tente de novo.
2. Ao terminar, aperte RST (ou desligue e ligue) com o MicroSD inserido.
3. A tela deve mostrar "T-Embed AI", a versão e "Iniciando: …" trocando de etapa, depois o mascote entrando e a tela inicial. **O mascote é laranja**; se ele aparecer azul, veja a nota sobre cores abaixo.
4. Siga a tabela da **Fase 1** em VALIDATION.md: boot, display, backlight, encoder, botões, LEDs, MicroSD.
5. Abra **Sistema** e confira: Firmware v1.1.0-rc.10, Último reinício "ligada", Modo de segurança "não".

Se a tela ficar parada em "Iniciando: <etapa>" ou mostrar "Boot anterior parou em: <etapa>", anote a etapa: ela diz onde o boot trava.

Se a tela ficar totalmente preta:

1. Anote se os LEDs em volta do encoder acendem (terracota no boot).
2. Web Flasher → **Reiniciar placa e ver log** e copie o registro inteiro.
3. Web Flasher → **Gravar teste de tela**. Se ele alternar vermelho, verde, azul e branco, a gravação funciona e o problema está no firmware; se a tela continuar preta, o problema está na gravação ou na placa. Depois grave a imagem oficial de novo.

Se as cores vierem trocadas ou invertidas: Configurações → Tela → "Trocar vermelho e azul" ou "Inverter cores".

Se aparecerem pontos, riscos ou linhas deslocadas na tela: Configurações → Tela → "Velocidade da tela" → 40 MHz, e avise. A interface usa o barramento da tela a 80 MHz, como o Bruce nesta placa; o boot e o modo de segurança usam 40 MHz.

## Rodada 2: interface, Wi-Fi e IA (20 min)

1. Tabela da **Fase 2** (Início, transições, teclado virtual, Configurações).
2. Web Flasher → Configurar Wi-Fi, ou Configurações → Wi-Fi na própria placa. Se não conectar ou cair, abra Configurações → Wi-Fi → **Diagnóstico**: a tela mostra se a rede salva apareceu na busca (sinal, canal e segurança), a tentativa em andamento, o motivo da última falha com os códigos do driver e uma dica do que fazer. No console do Web Flasher, `wifi diag` mostra o mesmo texto. `LOGS/system.log` registra cada falha e queda com o motivo, a intensidade do sinal e o canal (sem o nome da rede).
3. Se não conectar de jeito nenhum: Web Flasher → **Gravar teste de Wi-Fi** (não apaga a flash), espere a tela mostrar o resumo (30 s a 2 min), clique em Desconectar e em **Ver resultado do teste de Wi-Fi**. Anote as linhas do resumo: as duas buscas (redes e tempo), a rede salva (sinal, canal, segurança), as três formas de conexão (OK ou os motivos) e a internet (DNS, HTTP, HTTPS com resposta 401). Depois grave a imagem oficial com "Instalação limpa" desmarcada.
4. Web Flasher → Configurar IA com a sua chave (ou Configurações → IA).
5. Tabela da **Fase 3**: Chat com Claude e com Gemini, streaming, histórico depois de reiniciar, anexo de imagem e de código, ditado.
6. Anote o tempo até a primeira palavra da resposta.
7. **Bate-papo** (precisa da chave do Google): Início → Bate-papo, gire para escolher a voz, clique e fale. Confira: a resposta sai pelo alto-falante sem falhas nem estalos; a placa volta a ouvir sozinha; clique interrompe; girar muda o volume; a conversa aparece no Chat. Anote o tempo entre parar de falar e ouvir a resposta. Se ela cortar a sua fala no meio ou demorar a perceber que você terminou, anote.
8. No Chat com o Claude, segure → **Ditar por voz**, envie e ouça a resposta. Depois segure → **Ouvir a resposta**.
9. **Agente** (com o Claude e depois com o Gemini): tabela "Agente no Chat" em [VALIDATION.md](VALIDATION.md). Comece por "acenda os LEDs de azul e me avise em 1 minuto" e anote se a resposta chegou, se os LEDs mudaram e se o aviso tocou com a tela desligada.
10. **Agente por voz**: tabela "No Bate-papo", na mesma página. Anote o tempo entre pedir e a ação acontecer.

## Rodada 3: arquivos, editor e terminal (15 min)

1. Tabelas das **Fases 4 e 5**.
2. Anote o tempo para abrir um arquivo de texto de cerca de 5 MB e a velocidade de cópia mostrada.
3. No terminal, rode `status`, `mem`, `diag` e `lab`.

## Rodada 4: USB e scripts (15 min)

1. Tabela da **Fase 6** em Windows (e Linux, se tiver): digitar no computador, enviar um arquivo com o `tembed_receiver.py`, voltar ao modo console.
2. Tabela da **Fase 7**: os exemplos do app Scripts, um script com erro, parar no meio, `input()`.
3. Anote o tempo do `primos.py`.

Voz no PC (T-Embed PC instalado pelo `Instalar.bat` da página do Web Flasher):

1. Na janela do T-Embed PC, escreva "abra a calculadora" e clique em **Testar pedido**: a calculadora abre sem a placa.
2. Conecte o cabo, abra Início → **Voz no PC** e clique para ligar. A placa mostra "O que eu faço no computador?" e a janela mostra "Placa conectada".
3. Clique, diga "abra o Chrome e pesquise receita de pão" e clique de novo. Anote o que a placa mostrou como fala entendida.
4. Diga "desligue o computador": a placa pergunta, com **Cancelar** já marcado. Cancele.
5. Puxe o cabo durante um pedido e reconecte: a tela volta a pedir o cabo e depois fica pronta.

Agente no computador: tabela "No computador" em [VALIDATION.md](VALIDATION.md). Comece no Chat por "que janelas estão abertas no meu computador?" e depois "que erro é este na minha tela?".

Celular (instale o APK da página do Web Flasher; Android 10 ou mais novo):

1. Na placa, Início → **Celular** e clique para ligar o Bluetooth. Em Sistema, anote a memória interna livre antes e depois.
2. No aplicativo, **Conectar**, e digite o código que aparece na placa. Anote quanto demorou.
3. Abra o **Controle remoto**: gire, clique, segure e volte. Anote a resposta em ms mostrada na tela Aparelho e se a imagem acompanha.
4. Abra uma conversa no Chat pela placa e escreva com o teclado do celular.
5. Em **Arquivos**, envie uma foto com a placa no Wi-Fi e outra sem Wi-Fi. Anote as duas velocidades.
6. Afaste-se até cair no meio de um envio e volte: ele continua sozinho.
7. Com o Bluetooth ligado, faça uma pergunta no Chat (a IA usa a mesma memória). Se falhar, mande o `LOGS/system.log`.

## Rodada 5: Hardware Lab (20 min)

1. Tabela da **Fase 8**, seção por seção. Saia de cada seção pelo botão voltar.
2. Anote: quadros por segundo do display, velocidades de gravação e leitura do MicroSD, versão do CC1101, se o nRF24 existe na sua unidade.

## Rodada 6: energia e estabilidade (30 min ou mais, a placa pode ficar parada)

1. Tabela da **Fase 9**: escurecer, desligar a tela, CPU a 80 MHz, resposta da IA com a tela desligada, tela segura acordada.
2. Com um medidor USB (ou Lab → Bateria, corrente média), anote o consumo com a tela ligada, escurecida e desligada.
3. Use a placa por 30 min alternando Chat, Arquivos, Editor e Lab, e confira a memória interna mínima em Sistema.

## Como me mandar os resultados

1. Em **Sistema → Salvar relatório de diagnóstico** (ou `diag salvar` no terminal). O relatório não tem senhas, chaves, nomes de rede nem o MAC.
2. Copie do MicroSD, pasta `T-EMBED-AI/LOGS`: o relatório `diagnostico-….txt` e o `system.log`.
3. Preencha a tabela abaixo (ou só escreva o que falhou) e mande junto.

Se a placa reiniciar sozinha em algum momento, salve o relatório logo depois: ele mostra o motivo, quanto tempo a sessão durou e qual tela estava aberta. Depois de três falhas seguidas a placa liga em **modo de segurança** (sem conectar o Wi-Fi sozinha); Sistema → Reiniciar normalmente sai dele.

| Rodada | Passou | Falhou (o quê) | Medidas |
| --- | --- | --- | --- |
| 1. Gravar e ligar | | | |
| 2. Interface, Wi-Fi e IA | | | tempo até a primeira palavra: |
| 3. Arquivos, editor e terminal | | | abrir 5 MB: · cópia: |
| 4. USB e scripts | | | `primos.py`: |
| 5. Hardware Lab | | | FPS: · SD grava/lê: · CC1101: · nRF24: |
| 6. Energia e estabilidade | | | mA ligada / escurecida / desligada: · memória mínima: |
