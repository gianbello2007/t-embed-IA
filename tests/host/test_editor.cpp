#include <cassert>
#include <cstdio>
#include <string>
#include <random>
#include "editor/TextBuffer.h"
#include "editor/Syntax.h"
#include "editor/LineDiff.h"

struct StrSource : TextSource {
  std::string s;
  uint32_t size() const override { return s.size(); }
  size_t read(uint32_t off, char* out, size_t len) override {
    if (off >= s.size()) return 0;
    size_t n = std::min(len, s.size() - off);
    memcpy(out, s.data() + off, n);
    return n;
  }
};
struct StrSink : TextSink {
  std::string s;
  bool write(const char* d, size_t n) override { s.append(d, n); return true; }
};

static std::string dump(TextBuffer& b) { StrSink k; assert(b.write(k)); b.abortSave(); return k.s; }

static void load(TextBuffer& b, StrSource& src, size_t budget = 7) {
  b.beginIndex(&src);
  bool done = false;
  while (!done) { bool ok = b.indexStep(budget, done); if (!ok) { printf("err %s\n", b.error()); assert(false);} }
}

static void roundtrip(const std::string& text) {
  StrSource src; src.s = text; TextBuffer b; load(b, src);
  std::string out = dump(b);
  if (out != text) { printf("roundtrip mismatch for [%s] -> [%s]\n", text.c_str(), out.c_str()); assert(false); }
  assert(b.byteSize() == text.size());
}

int main() {
  // Roundtrips (pure LF or pure CRLF, BOM, no final newline, empty).
  for (const char* t : {"", "a", "a\n", "a\nb", "a\nb\n", "\n", "\n\n", "abc\r\ndef\r\n", "x\r\ny", "\xEF\xBB\xBFhello\nworld\n", "\xEF\xBB\xBF"}) roundtrip(t);
  // Long file with blocks spanning cache.
  std::string big;
  for (int i = 0; i < 20000; ++i) big += "linha " + std::to_string(i) + " com texto ç\n";
  roundtrip(big);

  StrSource src; src.s = big; TextBuffer b; load(b, src, 100000);
  assert(b.lineCount() == 20000);
  PString l; b.line(12345, l); assert(l == "linha 12345 com texto ç");
  // Edits + undo
  PVector<PString> ins; TextBuffer::splitLines("novo1\nnovo2", 11, ins);
  assert(ins.size() == 2);
  b.insertLines(1, ins);
  assert(b.lineCount() == 20002); b.line(2, l); assert(l == "novo2");
  assert(b.modified());
  b.deleteLines(0, 1); b.line(0, l); assert(l == "novo1");
  PVector<PString> rep(1); rep[0] = "trocada";
  b.replaceLines(5, 1, rep); b.line(5, l); assert(l == "trocada");
  assert(b.undo()); b.line(5, l); assert(l == "linha 4 com texto ç");
  assert(b.undo()); b.line(0, l); assert(l == "linha 0 com texto ç");
  assert(b.undo()); assert(dump(b) == big); assert(!b.modified());
  // find
  size_t fl, fc;
  assert(b.find("LINHA 19999", false, 100, 0, fl, fc) && fl == 19999 && fc == 0);
  assert(b.find("linha 5 ", true, 19999, 0, fl, fc) && fl == 5);
  assert(!b.find("inexistente", false, 0, 0, fl, fc));
  // find wrap within same line
  { StrSource s2; s2.s = "ab ab\n"; TextBuffer c; load(c, s2); assert(c.find("ab", true, 0, 1, fl, fc) && fl==0 && fc==3); assert(c.find("ab", true, 0, 4, fl, fc) && fc==0); }
  // replaceAll as one undo step
  size_t n = b.replaceAll("texto", "TXT", true);
  assert(n == 20000); b.line(7, l); assert(l == "linha 7 com TXT ç");
  assert(b.undoDepth() == 1); assert(b.undo()); assert(dump(b) == big);
  // Save + rebase
  b.replaceAll("com", "sem", true);
  StrSink sink; assert(b.write(sink));
  StrSource src2; src2.s = sink.s; b.commitSave(&src2);
  assert(!b.modified()); assert(b.undoDepth() == 0);
  b.line(19999, l); assert(l == "linha 19999 sem texto ç");
  assert(dump(b) == sink.s);
  // delete all keeps one line
  { StrSource s3; s3.s = "a\nb\n"; TextBuffer c; load(c, s3); c.deleteLines(0, 2); assert(c.lineCount() == 1); assert(dump(c) == "\n"); c.undo(); assert(dump(c) == "a\nb\n"); }
  // new doc
  { TextBuffer c; assert(c.lineCount()==1); assert(dump(c)=="\n"); PVector<PString> x(1); x[0]="print(1)"; c.replaceLines(0,1,x); assert(dump(c)=="print(1)\n"); }
  // binary
  { StrSource s4; s4.s = std::string("ab\0cd", 5); TextBuffer c; c.beginIndex(&s4); bool done=false; assert(!c.indexStep(100, done)); }
  // mixed endings normalize
  { StrSource s5; s5.s = "a\r\nb\nc\r\n"; TextBuffer c; load(c, s5); assert(c.mixedEndings()); assert(c.ending()==TextBuffer::Ending::kCrLf); assert(dump(c)=="a\r\nb\r\nc\r\n"); }

  // Syntax
  PVector<syntax::Span> sp;
  const char* py = "def foo(x): return \"oi\" # comentário";
  syntax::highlight(syntax::Lang::kPython, py, strlen(py), sp);
  size_t covered = 0; for (auto& s : sp) { assert(s.start == covered); covered += s.length; }
  assert(covered == strlen(py));
  assert(sp[0].kind == syntax::Kind::kKeyword && sp[0].length == 3);
  assert(sp.back().kind == syntax::Kind::kComment);
  for (auto lang : {syntax::Lang::kJavaScript, syntax::Lang::kCpp, syntax::Lang::kJson, syntax::Lang::kMarkdown, syntax::Lang::kMarkup, syntax::Lang::kIni, syntax::Lang::kPlain}) {
    const char* samples[] = {"#include <Arduino.h>", "const x = `a${b}`; // c", "{\"k\": [1, -2.5, true]}", "## Título", "- item **negrito** `code` [a](b)", "<a href=\"x\">t</a> <!-- c -->", "[sec]", "key = \"v\"", "  * cont", "\"unterminated", "", "x = 0x1F + .5", "/* a */ b /* c"};
    for (const char* s : samples) {
      syntax::highlight(lang, s, strlen(s), sp);
      size_t c = 0; for (auto& q : sp) { assert(q.start == c); c += q.length; } assert(c == strlen(s));
    }
  }
  assert(syntax::forPath("/a/b.PY") == syntax::Lang::kPython);
  assert(syntax::forPath("/a.b/c") == syntax::Lang::kPlain);

  // Diff
  auto mk = [](std::initializer_list<const char*> v) { PVector<PString> o; for (auto s : v) o.emplace_back(s); return o; };
  PVector<diff::Run> runs;
  auto A = mk({"a","b","c","d","e"}); auto B = mk({"a","x","c","d","e","f"});
  assert(diff::lines(A, B, runs));
  // reconstruct B from runs and verify
  auto apply = [](const PVector<PString>& a, const PVector<PString>& bb, const PVector<diff::Run>& r) {
    PVector<PString> out; uint32_t ai = 0, bi = 0;
    for (auto& x : r) {
      if (x.op == diff::Op::kEqual) { assert(x.a == ai && x.b == bi); for (uint32_t k=0;k<x.count;++k){ assert(a[ai+k]==bb[bi+k]); out.push_back(a[ai+k]);} ai+=x.count; bi+=x.count; }
      else if (x.op == diff::Op::kDelete) { assert(x.a == ai); ai += x.count; }
      else { assert(x.b == bi); for (uint32_t k=0;k<x.count;++k) out.push_back(bb[bi+k]); bi += x.count; }
    }
    assert(ai == a.size() && bi == bb.size());
    return out;
  };
  assert(apply(A, B, runs) == B);
  auto st = diff::stats(runs); assert(st.inserted == 2 && st.deleted == 1);
  // random tests
  std::mt19937 rng(42);
  for (int t = 0; t < 400; ++t) {
    PVector<PString> a, bb;
    int na = rng() % 40, nb = rng() % 40;
    for (int i = 0; i < na; ++i) a.emplace_back(std::to_string(rng() % 6).c_str());
    for (int i = 0; i < nb; ++i) bb.emplace_back(std::to_string(rng() % 6).c_str());
    diff::lines(a, bb, runs, 800);
    assert(apply(a, bb, runs) == bb);
    // minimality sanity vs fallback: edits count <= na+nb
    auto s = diff::stats(runs); assert(s.inserted + s.deleted <= (uint32_t)(na + nb));
  }
  // fallback path
  { PVector<PString> a, bb; for (int i=0;i<50;++i){ a.emplace_back(("a"+std::to_string(i)).c_str()); bb.emplace_back(("b"+std::to_string(i)).c_str()); }
    assert(!diff::lines(a, bb, runs, 10)); assert(apply(a, bb, runs) == bb); }
  printf("editor tests OK\n");
}
