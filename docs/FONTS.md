# Fontes e ícones

As fontes da interface são geradas por `tools/gen_fonts.py` como tabelas C (`include/ui/FontData.h`): registros de caractere ordenados por código, mais os bitmaps com alfa de 8 bits. Ficam na flash e são lidas direto de lá, sem cópia para a RAM.

| Arquivo | Família | Tamanho | Uso |
| --- | --- | ---: | --- |
| `FontSmall.h` | Inter Medium + DejaVu Sans | 12 px | detalhes, rótulos, dicas |
| `FontBody.h` | Inter Regular + DejaVu Sans | 15 px | listas, texto do chat |
| `FontBold.h` | Inter SemiBold + DejaVu Sans | 15 px | negrito, cartões |
| `FontHeading.h` | Source Serif 4 Medium + DejaVu Sans | 16 px | título na barra, seções |
| `FontTitle.h` | Source Serif 4 Medium | 20 px | títulos |
| `FontDisplay.h` | Source Serif 4 Regular | 29 px | saudação do Início |
| `FontMono.h` | DejaVu Sans Mono (com caracteres de caixa) | 13 px | código, terminal, tabelas |
| `FontClock.h` | Source Serif 4 Regular (só dígitos e `:`) | 46 px | contagem |

DejaVu Sans entra só nos caracteres que a família principal não tem. Cobertura das fontes de texto: ASCII e Latin-1 (todos os acentos do português), pontuação tipográfica, setas, letras gregas e os símbolos matemáticos usados pelo teclado e pelo TeX (∑ ∫ √ ∞ ≤ ≥ ≠ ≈ ± × ÷ ∂ ∇ ∈ ∀ ∃ …). Apenas o plano multilíngue básico (BMP). O simulador (`tests/sim`) confere se todo caractere usado nas telas existe na fonte.

Os ícones (`include/ui/Icons.h`) são gerados por `tools/gen_icons.mjs` a partir do Lucide, como máscaras de alfa de 4 bits em seis tamanhos (12 a 32 px), com traço mais fino nos maiores para o peso ficar igual.

## Licenças

- **Inter**, de Rasmus Andersson: SIL Open Font License 1.1. A OFL permite embutir a fonte em software, inclusive comercial, desde que a fonte não seja vendida isoladamente e o aviso de licença acompanhe a distribuição.
- **Source Serif 4**, da Adobe: SIL Open Font License 1.1.
- O aplicativo Android usa a Source Serif 4 Medium (`android/app/src/main/res/font/source_serif.ttf`, subconjunto latino do pacote `@fontsource/source-serif-4`) e ícones do Lucide.
- **DejaVu Sans / DejaVu Sans Mono**: licença Bitstream Vera com extensões em domínio público (DejaVu changes). Permite uso, modificação e redistribuição.
- **Lucide**: licença ISC (parte dos ícones vem do Feather, MIT).

As fontes e os SVGs originais não são copiados para o repositório; apenas os bitmaps renderizados que o firmware usa.

O mascote é desenhado em código próprio (`src/ui/Mascot.cpp`), uma homenagem ao do Claude Code. Este é um projeto pessoal, sem vínculo com a Anthropic; "Claude" e o mascote pertencem a ela.

## Regenerar

```bash
pip install pillow fonttools brotli
# Debian/Ubuntu: apt install fonts-inter fonts-dejavu-core
npm pack @fontsource/source-serif-4      # descompacte; os arquivos ficam em package/files
FONT_DIR=package/files python tools/gen_fonts.py

npm pack lucide-static                   # descompacte; precisa de Playwright com Chromium
LUCIDE_DIR=package/icons node tools/gen_icons.mjs
```
