# T-Embed AI

Firmware modular para transformar a LILYGO T-Embed CC1101 Plus em um assistente de produtividade portátil. A inteligência artificial é sempre remota: este firmware nunca tenta executar um modelo de linguagem no ESP32-S3.

A imagem atual (Fase 2) tem interface própria com apps, transições animadas, fontes suaves, teclado virtual e configurações salvas na NVS, além da base da Fase 1: display, encoder, MicroSD, bateria, Wi-Fi e console USB. Recursos não implementados não aparecem como funcionais.

## Estado atual

| Área | Estado |
| --- | --- |
| Plataforma específica T-Embed | Baseada no mapa de pinos oficial, pendente de confirmação da revisão física |
| Display ST7789 em 320 x 170 | Implementado na fundação |
| Encoder e botão de usuário | Implementado por eventos, com clique e pressionamento longo |
| LEDs WS2812 | Serviço centralizado de estado implementado |
| MicroSD e diretórios | Implementado; informa ausência ou erro de montagem |
| Descoberta PN532 / BQ27220 / BQ25896 | Implementada por I2C; não altera o carregador |
| Bateria (BQ27220 + status do BQ25896) | Telemetria somente leitura; tela própria |
| Wi-Fi | Redes salvas na NVS, busca, reconexão automática; configuração na própria placa, pelo Web Flasher ou console USB |
| Interface (Fase 2) | AppManager, Início com relógio e carrossel, teclado virtual, Configurações, Sistema |
| Relógio | NTP com fuso configurável |
| IA / voz / USB HID | Não implementados; sem respostas simuladas |
| CC1101 / nRF24 / IR | Não inicializados nesta etapa; nenhuma transmissão é feita |

## Compilar

Instale PlatformIO Core e execute:

```powershell
pio run -e t_embed_ai
pio run -e t_embed_ai -t upload
pio device monitor -b 115200
```

Leia [docs/BUILD.md](docs/BUILD.md) antes da primeira gravação e [docs/HARDWARE_AUDIT.md](docs/HARDWARE_AUDIT.md) antes de conectar um nRF24L01 ou testar rádios.

## Instalação rápida

Após o workflow **Build firmware and publish Web Flasher** concluir com sucesso, abra o [Web Flasher](https://gianbello2007.github.io/t-embed-IA/) no Chrome ou Edge, conecte a placa por USB-C e clique em **Gravar imagem oficial**. O pacote publicado contém os binários e hashes gerados pelo próprio build; nenhuma imagem é disponibilizada manualmente sem uma compilação aprovada.

## Configurar o Wi-Fi

Com a imagem gravada e a placa ligada, abra o painel **Configurar Wi-Fi** do Web Flasher, informe a rede e a senha e clique em **Enviar para a placa**. Também é possível usar qualquer monitor serial a 115200 baud:

```text
wifi add "Minha Rede" "minha senha"
wifi scan
status
```

## Navegação

| Controle | Ação |
| --- | --- |
| Girar o encoder | mover a seleção / rolar |
| Clicar o encoder | abrir / confirmar |
| Segurar o encoder | ação secundária (no teclado: próxima categoria) |
| Clicar o botão de usuário | voltar (no teclado: apagar) |
| Segurar o botão de usuário | voltar ao Início (no teclado: cancelar) |

Para conectar ao Wi-Fi na própria placa: Configurações → Wi-Fi → Buscar redes → escolha a rede → digite a senha no teclado → OK.

## Documentação

- [Auditoria de hardware](docs/HARDWARE_AUDIT.md)
- [Arquitetura](docs/ARCHITECTURE.md)
- [Integração da IA](docs/API_INTEGRATION.md)
- [Compilação e gravação](docs/BUILD.md)
- [Plano de validação](docs/VALIDATION.md)
- [Fontes e licenças](docs/FONTS.md)
- [Web Flasher](webflasher/README.md)
- [Registro de mudanças](CHANGELOG.md)

## Licença

MIT. Consulte [LICENSE](LICENSE).
