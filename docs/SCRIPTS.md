# Scripts: Python e JavaScript no T-Embed AI

A Fase 7 transforma a placa em um pequeno ambiente de execução de scripts. Os dois interpretadores são bibliotecas reais compiladas no firmware e rodam no próprio ESP32-S3. Nenhuma execução é simulada, e a IA continua sendo só remota: ela escreve código, mas quem executa é o usuário, depois de revisar.

C++ não tem interpretador nem compilador no aparelho. Arquivos `.cpp` e `.h` são só código-fonte: dá para criar, editar, mandar para a IA, salvar e enviar ao computador por USB.

## Onde executar

| De onde | Como |
| --- | --- |
| App **Scripts** (Início) | Executar script… (escolhe um `.py`, `.js` ou `.mjs` em `SCRIPTS`), novos scripts, exemplos, permissões padrão |
| **Arquivos** | Folha de ações de um `.py` / `.js`: **Executar** |
| **Editor** | Menu (segurar): **Executar** roda o que está na tela, salvo ou não |
| **Terminal** | `run <arquivo|n>`, `python <arquivo|n>` (`py`, `python3`), `js <arquivo|n>` (`node`); `n` é um bloco de código de uma resposta da IA |
| **Chat** e visualizador de código | Blocos Python ou JavaScript: **Executar** |

Toda execução passa pela tela de confirmação: nome, motor, linhas e tamanho, e as permissões (arquivos, LEDs, tempo máximo, memória). Código vindo da IA aparece marcado como "Gerado pela IA: revise antes de executar". Nada roda antes de **Executar agora**.

Durante a execução o console mostra a saída (erros em vermelho), o tempo e o estado. `input()` / `prompt()` abrem o teclado virtual; o tempo de espera pela resposta não conta no limite. Clicar ou apertar o botão para o script na hora. No fim: tempo, memória usada, e em caso de erro a linha e a mensagem, com as ações executar de novo, abrir no editor na linha do erro, pedir à IA para corrigir (a correção volta como diferença para revisar), salvar o script, salvar a saída em `<nome>-saida.txt` e copiar a saída.

## Permissões e isolamento

| Recurso | Regra |
| --- | --- |
| Arquivos | Só a pasta do script e as subpastas. Opções: nenhum, ler a pasta, ler e gravar na pasta. Código salvo na raiz do cartão, em `/T-EMBED-AI` ou em `CONFIG`, `TEMP` e `ASSETS` recebe a pasta da linguagem (`SCRIPTS/PYTHON` ou `SCRIPTS/JAVASCRIPT`), nunca o cartão inteiro nem as configurações. `..` que sai da pasta e nomes inválidos para FAT são recusados (`OSError` / exceção). |
| Imports Python | `import modulo` lê `modulo.py` da pasta do script mesmo sem a permissão de arquivos (é código que o usuário escolheu rodar). |
| LEDs | Só com "LEDs: permitir". O brilho máximo das Configurações continua valendo e o estado normal volta no fim. |
| Rede, Wi-Fi, chaves de API, rádios, IR, GPIO, configurações | Inacessíveis: os motores só chegam à placa pelas funções de `script_host_t` (`include/script/ScriptApi.h`). `tools/check-project.mjs` falha se `machine`, `network`, `socket`, `ssl`, `os` nativo ou VFS forem ligados no MicroPython, ou se os motores incluírem cabeçalhos de Wi-Fi, GPIO ou MicroSD. |
| Tempo | 10 s, 30 s, 1 min (padrão), 5 min, 30 min ou sem limite. |
| Memória | 256 KB, 512 KB, 1 MB (padrão) ou 2 MB na PSRAM. No Python é o heap do coletor de lixo; no JavaScript é o limite do runtime (`JS_SetMemoryLimit`). |
| Pilha | Tarefa própria de 32 KB na RAM interna (núcleo 0, prioridade 1); recursão profunda vira erro (`RuntimeError` / `RangeError`), não trava a placa. |

O botão de parar e o tempo máximo não podem ser capturados pelo script: no MicroPython usam o *VM abort* (`mp_sched_vm_abort`, verificado a cada 64 saltos do interpretador), no QuickJS o *interrupt handler*, que lança um erro não capturável. `try/except BaseException` e `try/catch` não seguram a parada, nem durante `sleep()` ou `input()`.

## O que cada linguagem tem

**Python (MicroPython 1.29, não é CPython).** `print`, `input`, `open` (texto e binário, `r`, `w`, `a`, `x`, `with`), `os` (`listdir`, `remove`, `mkdir`, `stat`, `path.exists/isdir/isfile/getsize/join/basename/dirname/splitext`), `json` (incluindo `load`/`dump` em arquivos e `indent`/`sort_keys`), `re`, `math`, `cmath`, `random`, `time` (`sleep`, `sleep_ms`, `ticks_ms`, `ticks_diff`, `time`, `localtime`), `struct`, `array`, `collections`, `heapq`, `binascii`, `io`, `sys` (`exit`, `argv`, `version`), inteiros grandes, `float` de precisão dupla, f-strings. Módulo `tembed`: `led(i, r, g, b)`, `leds(r, g, b)`, `leds_off()`, `led_count()`, `permissions()`. Sem `pip`, threads, rede e módulos em C de terceiros. `json.dumps` grava UTF-8 direto (o `ensure_ascii` é ignorado).

**JavaScript (QuickJS-ng 0.18, ES2023; não é Node.js nem navegador).** `console.log/info/warn/error` (objetos em JSON), `print`, `prompt`/`input`, `sleep(ms)`, `setTimeout`, `setInterval`, `clearTimeout`, `clearInterval`, `Promise`, `async/await`, classes, `BigInt`, `Map`, `Set`, expressões regulares, `JSON`, `Date`. `fs`: `readFile(caminho[, 'bytes'])`, `writeFile`, `appendFile`, `stat` (`{isDir, size}` ou `null`), `list`, `remove`, `mkdir`, e os apelidos `readFileSync`, `writeFileSync`, `appendFileSync`, `existsSync`, `readdirSync`, `unlinkSync`, `mkdirSync`, `statSync`. `tembed`: `led(i, r, g, b)`, `leds(r, g, b)`, `ledsOff()`, `ledCount()`, `permissions()`. Sem `require`, `import`, `npm`, `fetch` e DOM. Uma Promise rejeitada sem tratamento termina o script com erro.

Os exemplos instalados pelo app Scripts (`ola`, `leds_arco_iris` / `leds`, `arquivos`, `primos`, `async`) mostram cada recurso. A IA do terminal e do editor recebe essa lista para escrever código que roda aqui.

## Escolha dos motores

A especificação pede comparar tamanho, memória, compatibilidade, integração, estabilidade, desempenho e licença, sem escolher por popularidade. A placa tem 16 MB de flash e 8 MB de PSRAM, então o tamanho pesa menos que a compatibilidade com o código que as IAs escrevem hoje.

### Python

| Opção | Licença | Linguagem | Integração no firmware | Situação |
| --- | --- | --- | --- | --- |
| **MicroPython** | MIT | Python 3 (subconjunto, com f-strings, inteiros grandes) | Porta *embed* oficial desde a v1.20: só o núcleo, sem sistema próprio; GC com heap em memória que nós damos; *VM abort* para parar | Ativo, lançamentos regulares, porta ESP32 oficial |
| CircuitPython | MIT | Python 3 (derivado do MicroPython) | Feito para ser o sistema inteiro da placa, não uma biblioteca | Ativo, mas não serve para embutir |
| PocketPy | MIT | Python 3 (subconjunto) | Biblioteca C pequena, fácil de embutir | Mais novo e bem menos usado em microcontroladores |

Escolha: **MicroPython 1.29.0**, porta embed, configurado em `lib/micropython/mpconfigport.h` (nível de recursos "extra", `float` duplo, inteiros grandes, sem `machine`, rede, `os` nativo e VFS).

### JavaScript

| Opção | Licença | Linguagem | Memória | Situação |
| --- | --- | --- | --- | --- |
| **QuickJS-ng** | MIT | ES2023: `let/const`, classes, arrow functions, `async/await`, BigInt | Maior que os outros, mas com limite de memória e de pilha próprios | Fork ativo do QuickJS de Fabrice Bellard, lançamentos frequentes |
| QuickJS (original) | MIT | ES2023 | Igual | Lançamentos espaçados |
| Duktape | MIT | ES5.1 com poucos recursos de ES2015 (sem `async/await` e sem classes) | Pequeno | Sem lançamento novo desde 2022 |
| JerryScript | Apache-2.0 | ES5.1 e parte de ES2015+ | Muito pequeno (feito para dezenas de KB de RAM) | Lançamentos espaçados |
| mJS | GPLv2 ou comercial | Subconjunto restrito de JS | Mínimo | Licença incompatível com distribuir o firmware sem abrir tudo sob GPL; código das IAs não roda |
| Elk | AGPLv3 ou comercial | Subconjunto mínimo | Mínimo | Mesmo problema de licença e de compatibilidade |

Escolha: **QuickJS-ng 0.18.0**. Código gerado por IA usa `const`, arrow functions, template strings, classes e `async/await` quase sempre; Duktape e JerryScript recusariam boa parte dele, e mJS e Elk têm licenças e subconjuntos que não servem. O QuickJS-ng tem limite de memória (`JS_SetMemoryLimit`), limite de pilha (`JS_SetMaxStackSize`), *interrupt handler* para parar, alocador próprio (usamos a PSRAM) e laço de jobs para Promises, que é o que o executor precisa. Compilamos sem `Atomics` (`__STDC_NO_ATOMICS__`) e sem asserts no firmware.

Tamanho medido no firmware (CI da Fase 7): a imagem passou de 23,0% para 31,9% da partição do app (2.341.173 de 7.340.032 bytes), cerca de 650 KB para os dois motores, e a RAM estática de 27,1% para 29,5% (96.556 bytes). O heap de cada execução vem da PSRAM e só existe enquanto o script roda.

## Como os motores entram no build

As fontes dos motores não ficam no repositório. `tools/runtimes/fetch.sh` baixa as duas versões fixadas, confere o commit exato (`0fd6c573…` para o MicroPython v1.29.0, `d7215b0a…` para o QuickJS-ng v0.18.0), gera as tabelas de QSTR e de módulos do MicroPython para a nossa configuração e copia o necessário para `lib/micropython` e `lib/quickjs`. O CI roda o script antes dos testes e do `pio run` (com cache). No computador:

```bash
bash tools/runtimes/fetch.sh   # precisa de git, make, gcc e Python 3 (Linux, macOS ou WSL)
pio run -e t_embed_ai
```

Licenças: MicroPython (MIT) e QuickJS-ng (MIT); os textos ficam em `lib/micropython/LICENSE` e `lib/quickjs/LICENSE` depois do `fetch.sh`.

## Testes

`tests/host/test_script_sandbox.cpp` cobre as regras de caminho (normalização, pastas proibidas, `..`, nomes inválidos, permissões). `tests/host/test_scripts.cpp` roda os dois motores de verdade no computador, com um host de teste que guarda o "MicroSD" numa pasta temporária e usa a mesma sandbox do firmware: saída, erros com a linha certa, `input`/`prompt` e cancelamento, parada e tempo máximo (inclusive com `try/except` e durante `sleep`), falta de memória, recursão, `sys.exit`, módulos, `json` em arquivos, permissões de arquivos e LEDs, tentativas de sair da pasta, imports, timers, Promises e rejeições sem tratamento. Também confere que toda a memória pedida ao host volta. O CI exige esses testes (`REQUIRE_RUNTIMES=1`).

Os testes no computador não substituem o teste na placa: desempenho, pilha de 32 KB no Xtensa, PSRAM e LEDs reais estão no protocolo da Fase 7 em [VALIDATION.md](VALIDATION.md).
