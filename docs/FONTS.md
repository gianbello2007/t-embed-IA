# Fontes

As fontes da interface são geradas por `tools/gen_fonts.py` no formato de fonte suave do TFT_eSPI (`.vlw`, alfa de 8 bits) e embutidas como arrays em `include/ui/fonts/`.

| Arquivo | Família | Tamanho | Uso |
| --- | --- | ---: | --- |
| `FontSmall.h` | Inter Medium | 12 px | cabeçalho, rótulos, dicas |
| `FontBody.h` | Inter Regular + DejaVu Sans (símbolos que faltam) | 15 px | listas, texto do chat |
| `FontTitle.h` | Inter SemiBold | 19 px | títulos |
| `FontBold.h` | Inter SemiBold + DejaVu Sans | 15 px | negrito e títulos no chat |
| `FontMono.h` | DejaVu Sans Mono (com caracteres de caixa) | 13 px | código, terminal, tabelas |
| `FontClock.h` | Inter Display Light (só dígitos e `:`) | 44 px | relógio da tela inicial |

Cobertura: ASCII e Latin-1 (todos os acentos do português), pontuação tipográfica, setas, letras gregas e os símbolos matemáticos usados pelo teclado (∑ ∫ √ ∞ ≤ ≥ ≠ ≈ ± × ÷ ∂ ∇ ∈ ∀ ∃ …). Apenas o plano multilíngue básico (BMP) é suportado pelo TFT_eSPI.

## Licenças

- **Inter**, de Rasmus Andersson: SIL Open Font License 1.1. A OFL permite embutir a fonte em software, inclusive comercial, desde que a fonte não seja vendida isoladamente e o aviso de licença acompanhe a distribuição.
- **DejaVu Sans / DejaVu Sans Mono**: licença Bitstream Vera com extensões em domínio público (DejaVu changes). Permite uso, modificação e redistribuição.

As fontes originais não são copiadas para o repositório; apenas os bitmaps renderizados que o firmware usa.

## Regenerar

```bash
pip install pillow fonttools
# Debian/Ubuntu: apt install fonts-inter fonts-dejavu-core
python tools/gen_fonts.py
```

Se as fontes estiverem em outra pasta, defina `FONT_DIR`.
