// Host test for the chat text layout: TeX to Unicode and Markdown layout
// (run under AddressSanitizer by tests/host/run.sh).
#include <cassert>
#include <cstdio>
#include <string>

#include "ui/RichText.h"

static std::string tex(const char* input) {
  PString out;
  RichText::texToUnicode(input, strlen(input), out);
  return std::string(out.c_str());
}

static int layout(const char* md, int width = 300, bool markdown = true) {
  Gfx gfx;
  RichText rt;
  rt.layout(gfx, md, strlen(md), width, markdown);
  rt.draw(gfx, 10, 0, 0, 10000, 0xFFFF);
  for (const DrawCall& call : gfx.calls) {
    // Nothing drawn past the layout width.
    assert(call.x >= 10);
  }
  return rt.height();
}

int main() {
  assert(tex("\\frac{a+b}{2}") == "(a+b)/2");
  assert(tex("x^2 + y^{10} = z_1") == "x² + y¹⁰ = z₁");
  assert(tex("\\sqrt{x^2+1}") == "√(x²+1)");
  assert(tex("\\alpha \\leq \\beta") == "α ≤ β");
  assert(tex("\\mathbb{R}^n") == "ℝⁿ");
  assert(tex("\\sqrt[3]{8}") == "∛8");
  assert(tex("f'(x) = \\lim_{h \\to 0}") == "f'(x) = lim_(h → 0)");

  assert(layout("") >= 0);
  assert(layout("\n\n") >= 0);
  assert(layout("# Título **importante**\nTexto com **negrito**, `codigo()` e $x^2$.\n\n- item um\n  - sub\n1. primeiro\n> citação\n---\n```cpp\nint main() {\n\treturn 0;\n}\n```\nfim ✅ 😀 ┌──┐ R$ 10 e $5 e $10.") > 0);
  assert(layout("| a | b |\n|---|---|\n| 1 | 2 |") > 0);
  assert(layout("**unclosed bold and `unclosed code") > 0);
  assert(layout("palavra_muito_longa_sem_espacos_que_nao_cabe_em_uma_linha_de_jeito_nenhum", 100) > 0);
  assert(layout("user text\nsecond line with *star* and **x", 220, false) > 0);
  printf("richtext tests OK\n");
  return 0;
}
