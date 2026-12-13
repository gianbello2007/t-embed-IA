# Plano de validação

## Executado no ambiente de desenvolvimento

| Verificação | Resultado |
| --- | --- |
| Estrutura nova do projeto | Criada |
| Auditoria de fontes oficiais | Concluída |
| Versão do PlatformIO/Core | Ausente inicialmente; build pendente de instalação |
| Instalação isolada do toolchain | Não concluída: o `curl.exe` do ambiente falhou ao adquirir credenciais TLS (`SEC_E_NO_CREDENTIALS`) ao buscar Python oficial. Nenhuma instalação global foi feita. |
| Compilação cruzada | Feita no GitHub Actions a cada push e pull request (o ambiente local de desenvolvimento não alcança o registro do PlatformIO) |
| Checagem estrutural | Aprovada em 25/11/2026 com `node tools/check-project.mjs` |
| Teste físico | Pendente: não há placa conectada a esta sessão |

Uma compilação sem erros não é considerada prova de funcionamento no dispositivo.

## Protocolo de teste físico da Fase 1

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Boot | Energize pela bateria e USB | UI abre sem reinicializações repetidas |
| Display | Observe splash e quatro painéis | imagem horizontal sem artefatos |
| Backlight | Ligue/desligue e observe 12/16 de brilho | brilho discreto e sem PWM visível |
| Encoder | Gire lentamente e rápido | seleção previsível, sem saltos excessivos |
| Botões | clique e pressione por >700 ms | retorno ao launcher conforme rodapé |
| LEDs | Observe após boot com/sem MicroSD | verde se SD montou, âmbar se não montou |
| MicroSD | Insira cartão e reinicie | diretórios criados e capacidade exibida |
| I2C | Abra Hardware e acompanhe Serial | endereços instalados são reportados corretamente |
| Segurança de energia | Meça/observe carga por 5 min | sem escrita de registradores BQ nesta versão |
| Bateria | Abra `Bateria` com e sem USB; rode `battery` no console | percentual e tensão plausíveis (3,3 a 4,2 V); corrente positiva com USB, negativa sem |
| Wi-Fi: provisionamento | Web Flasher → Configurar Wi-Fi com uma rede real | console responde `OK rede salva` e, em até 20 s, `Wi-Fi: conectado` |
| Wi-Fi: persistência | Reinicie a placa | reconecta sozinha sem novo envio |
| Wi-Fi: reconexão | Desligue o roteador por 1 min e religue | a tela passa por `Aguardando`/`Procurando` e volta a `Conectado` |
| Wi-Fi: busca | Na tela `Rede`, pressione o encoder | lista de redes ordenada por sinal, rede atual em verde |
| Console | Envie `help` e `status` a 115200 baud | respostas `OK`; a senha nunca aparece |
| Tela sem piscar | Fique 30 s em `Sistema` | atualização a cada segundo sem flicker |

## Protocolo de teste físico da Fase 2

| Teste | Procedimento | Critério de aprovação |
| --- | --- | --- |
| Abertura | Ligue a placa | animação "T-Embed AI" e, em seguida, relógio e carrossel |
| Cores | Compare o destaque coral e o fundo quase preto | cores corretas; se trocadas, Tela → "Trocar vermelho e azul" resolve e persiste após reiniciar |
| Fontes | Abra Sistema e Configurações | texto suave, acentos corretos (ç, ã, é) |
| Carrossel | Gire o encoder devagar e rápido no Início | um app por passo, animação contínua; sensibilidade ajustável em Entrada |
| Transições | Abra e feche apps | deslizamento sem rasgos nem piscadas |
| Voltar | Clique e segure o botão de usuário em telas internas | clique volta um nível; segurar volta ao Início |
| Teclado | Configurações → Wi-Fi → rede → senha | digitação, Shift, categorias, cursor, apagar e OK funcionam; senha aparece só como pontos |
| Wi-Fi pela placa | Conecte a uma rede real pelo teclado | toast de conexão e ícone de sinal na barra de status |
| Relógio | Com Wi-Fi, aguarde até 30 s | hora local correta conforme o fuso escolhido |
| Brilho e escurecer | Ajuste o brilho; aguarde o tempo de tela | brilho muda na hora; a tela escurece e o primeiro toque só acorda |
| Persistência | Mude brilho, fuso e LEDs e reinicie | valores mantidos |

## Bloqueadores antes da próxima fase

- Confirmar revisão física e a presença ou ausência de nRF24L01.
- Executar a compilação e corrigir qualquer incompatibilidade do pacote Arduino instalado.
- Executar o protocolo físico acima e registrar resultados reais.
- Definir o serviço de IA externo antes de criar o cliente de chat.
