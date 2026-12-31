# Celular: o aplicativo Android e a conexão

O aplicativo **T-Embed** (pasta `android/`) mostra a tela da placa no celular, gira o encoder e aperta os botões de longe, digita com o teclado do celular e copia arquivos nos dois sentidos. Do lado da placa, tudo fica em `src/phone/` e no app **Celular**.

> Testado contra o firmware rodando no simulador (as telas e o protocolo são o código real). **O Bluetooth em si ainda não foi testado na placa nem em um celular.**

## Como usar

1. Na placa, abra **Celular** e ligue o Bluetooth.
2. No celular, abra o aplicativo e toque em **Conectar**. O Android pede um código de 6 números: é o que aparece na tela da placa.
3. Depois disso, o aplicativo encontra a placa sozinho sempre que ela estiver ligada e por perto.

O Bluetooth fica ligado entre reinícios, até ser desligado no app Celular. Ele ocupa memória interna da placa; por isso vem desligado.

## A conexão

| | Bluetooth LE | Wi-Fi local |
|---|---|---|
| Para quê | tudo: controle, tela, texto, estado, arquivos | só arquivos, quando os dois estão na mesma rede |
| Quando | sempre que o aplicativo está conectado | aberto na hora, para arquivos maiores, e fechado depois |
| Segurança | LE Secure Connections com código na tela, vínculo guardado | AES-256-GCM com uma chave usada uma vez, enviada pelo Bluetooth já cifrado |

O ESP32-S3 só tem Bluetooth LE. O controle fica no Bluetooth mesmo com Wi-Fi porque, com os dois rádios ligados, o Wi-Fi da placa dorme entre um sinal e outro do roteador e responderia mais devagar. Sem Wi-Fi em comum, ou se a rede separar os aparelhos, o arquivo segue pelo Bluetooth sem ninguém precisar escolher.

O pareamento só é aceito com o app **Celular** aberto na tela. A placa guarda até 3 celulares e atende um por vez.

### Precisão

- Cada pacote do Bluetooth leva um contador: se faltar um, a conexão é refeita em vez de seguir com dados errados.
- Cada arquivo leva um CRC-32 do começo ao fim. O arquivo novo é escrito em `/T-EMBED-AI/TEMP/celular.part` e só troca de nome depois de conferido.
- Se a conexão cair no meio, o envio continua de onde parou (a placa guarda a parte recebida por 3 minutos) e o recebimento também.
- Cada giro e cada clique vai como um pedido próprio, na ordem; nenhum é juntado ou descartado.

## O protocolo (versão 1)

Um quadro é `tipo u8 | id u8 | tamanho u16 | dados` (até 4096 bytes de dados; números em little-endian). A resposta repete o `id` do pedido; o que a placa manda por conta própria usa `id` 0. A lista completa, com os campos, está em [`include/phone/Protocol.h`](../include/phone/Protocol.h), e o aplicativo tem a cópia em `android/protocol/`.

- **Bluetooth:** serviço `7e3b0001-5d1c-4c5a-9f27-2a6d9c1e7b10`, uma característica para escrever (`7e3b0002`) e uma para receber avisos (`7e3b0003`), as duas só com vínculo. Cada pacote é `contador u8 | bytes`; os quadros são cortados e emendados livremente.
- **Wi-Fi:** TCP. A placa abre a porta por 15 segundos e manda endereço, porta e chave. Cada registro é `tamanho u16 | cifrado | selo de 16 bytes`; o nonce tem a direção e um contador, então um registro repetido ou fora de ordem não abre.

### A tela

A placa compara a tela com a última que o celular recebeu e manda só o que mudou (`src/phone/ScreenCodec.cpp`), sem perder cor nem ponto. Nas telas reais do simulador, uma tela inteira nova ficou em uns 7 KB (de 106 KB) e uma letra digitada em 0,3 KB. A placa nunca fica mais de 2 imagens à frente do que o celular confirmou, então a imagem não acumula atraso quando o sinal está ruim. Sem o controle remoto aberto, nada disso roda.

## Limites

- Com o controle remoto aberto, a tela da placa não apaga sozinha.
- A chave das IAs e as senhas do Wi-Fi não são enviadas pelo protocolo. O campo de senha aparece no espelho como na placa, coberto.
- Apagar uma pasta apaga também o que está dentro dela; o aplicativo pergunta antes.
- Nomes de arquivos seguem as regras do cartão (sem `\ : * ? " < > |`).

## Assinatura do APK

O Android só atualiza um app quando a versão nova tem a mesma assinatura. A chave fica nos segredos `TEMBED_KEYSTORE_BASE64` e `TEMBED_KEYSTORE_PASSWORD` do repositório. Para criá-la, rode `android/tools/criar-chave.ps1` uma vez no Windows PowerShell: ele gera a chave e copia cada valor para você colar na página do GitHub, sem gravar nada em disco. Trocar ou apagar os segredos obriga quem já instalou a desinstalar o app uma vez. Sem eles (em um fork, por exemplo), o APK sai com a chave de depuração, que muda a cada compilação.

## Testes

- `tests/host/test_phone.cpp`: o compactador da tela e uma sessão inteira (arquivos, continuação, pedidos estragados).
- `tests/sim/run.sh` roda as telas do app Celular. `SIM_BUILD_ONLY=1 tests/sim/run.sh pasta` só compila e mostra o caminho; `sim --serve <porta> <pasta do cartão> <endereço>` liga o firmware simulado numa porta TCP no lugar do Bluetooth.
- `android/protocol` testa o cliente do aplicativo contra esse simulador, inclusive o Wi-Fi cifrado.
