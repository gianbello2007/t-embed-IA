// Host tests: code block extraction and the terminal's command-line helpers.
#include <cassert>
#include <cstdio>
#include <string>

#include "ai/CodeBlocks.h"
#include "terminal/CommandLine.h"

static std::string S(const PString& p) { return std::string(p.data(), p.size()); }

static PVector<CodeBlock> blocks(const char* text) {
  PVector<CodeBlock> out;
  codeblocks::extract(text, strlen(text), out);
  return out;
}

static void testCodeBlocks() {
  auto b = blocks("Aqui está:\n\n```python ola.py\nprint('oi')\n```\n\nPronto.");
  assert(b.size() == 1);
  assert(S(b[0].lang) == "python");
  assert(S(b[0].filename) == "ola.py");
  assert(S(b[0].code) == "print('oi')\n");
  assert(b[0].lines == 1 && b[0].closed);

  // Several blocks, aliases, keyed names, CRLF.
  b = blocks("```js title=\"app.js\"\r\nconsole.log(1)\r\n```\r\ntexto\n~~~~cpp:src/main.cpp\nint main(){}\n~~~~\n```\nsem linguagem\n```\n");
  assert(b.size() == 3);
  assert(S(b[0].lang) == "javascript" && S(b[0].filename) == "app.js");
  assert(S(b[0].code) == "console.log(1)\n");
  assert(S(b[1].lang) == "cpp" && S(b[1].filename) == "main.cpp");
  assert(S(b[2].lang).empty() && S(b[2].filename).empty());

  // A longer fence keeps shorter fences inside; info "py" maps to python.
  b = blocks("````markdown\n```py\nx = 1\n```\n````\n");
  assert(b.size() == 1);
  assert(S(b[0].lang) == "markdown");
  assert(S(b[0].code) == "```py\nx = 1\n```\n");
  assert(b[0].lines == 3);

  // Inline code is not a fence; unclosed block is kept and flagged.
  b = blocks("use ```a``` inline\n```py\nprint(1)\n");
  assert(b.size() == 1 && !b[0].closed && S(b[0].lang) == "python");

  // Unsafe or odd names are rejected; a bare file name gives the language.
  b = blocks("```python ../../etc/x.py\na\n```\n```python v1.2\nb\n```\n```main.go\nc\n```\n```bash file=\"a:b.sh\"\nd\n```\n");
  assert(b.size() == 4);
  assert(S(b[0].filename) == "x.py");  // directory part dropped
  assert(S(b[1].filename).empty());    // not a known extension
  assert(S(b[2].filename) == "main.go" && S(b[2].lang) == "go");
  assert(S(b[3].filename).empty());    // ':' not allowed

  // Indented fence strips the same indentation; empty blocks are skipped.
  b = blocks("  ```c\n  int x;\n    y();\n  ```\n```\n```\n");
  assert(b.size() == 1);
  assert(S(b[0].code) == "int x;\n  y();\n");

  // Helpers.
  assert(strcmp(codeblocks::extensionFor("py"), "py") == 0);
  assert(strcmp(codeblocks::extensionFor("javascript"), "js") == 0);
  assert(strcmp(codeblocks::extensionFor("klingon"), "txt") == 0);
  assert(strcmp(codeblocks::folderFor("python"), "/T-EMBED-AI/SCRIPTS/PYTHON") == 0);
  assert(strcmp(codeblocks::folderFor("ts"), "/T-EMBED-AI/SCRIPTS/JAVASCRIPT") == 0);
  assert(strcmp(codeblocks::folderFor("ino"), "/T-EMBED-AI/SCRIPTS/CPP") == 0);
  assert(strcmp(codeblocks::folderFor(""), "/T-EMBED-AI/DOCUMENTS") == 0);
  assert(strcmp(codeblocks::folderFor("json"), "/T-EMBED-AI/PROJECTS") == 0);
  CodeBlock unnamed;
  unnamed.lang = "python";
  assert(S(codeblocks::suggestedName(unnamed, 3)) == "codigo-3.py");
}

static void testTokenize() {
  char line[] = "  mv \"meu arquivo.txt\" 'outro nome.txt'  x\\y \"a\\\"b\"";
  char* argv[8];
  int argc = cmdline::tokenize(line, argv, 8);
  assert(argc == 5);
  assert(strcmp(argv[0], "mv") == 0);
  assert(strcmp(argv[1], "meu arquivo.txt") == 0);
  assert(strcmp(argv[2], "outro nome.txt") == 0);
  assert(strcmp(argv[3], "x\\y") == 0);
  assert(strcmp(argv[4], "a\"b") == 0);

  char open[] = "cat \"sem fim";
  assert(cmdline::tokenize(open, argv, 8) == -1);

  char many[] = "a b c d e";
  assert(cmdline::tokenize(many, argv, 3) == 3);

  char mixed[] = "a\"b c\"d";
  assert(cmdline::tokenize(mixed, argv, 8) == 1 && strcmp(argv[0], "ab cd") == 0);

  assert(strcmp(cmdline::rest("ai  explique isto ", 1), "explique isto ") == 0);
  assert(strcmp(cmdline::rest("fix main.py faltou import", 2), "faltou import") == 0);
  assert(strcmp(cmdline::rest("help", 1), "") == 0);
}

static void testResolve() {
  const char* cwd = "/T-EMBED-AI/SCRIPTS";
  assert(S(cmdline::resolve(cwd, "PYTHON")) == "/T-EMBED-AI/SCRIPTS/PYTHON");
  assert(S(cmdline::resolve(cwd, "..")) == "/T-EMBED-AI");
  assert(S(cmdline::resolve(cwd, "../../..")) == "/");
  assert(S(cmdline::resolve(cwd, "/")) == "/");
  assert(S(cmdline::resolve(cwd, "~")) == "/T-EMBED-AI");
  assert(S(cmdline::resolve(cwd, "~/DOCUMENTS/./a.md")) == "/T-EMBED-AI/DOCUMENTS/a.md");
  assert(S(cmdline::resolve(cwd, "//x//y/")) == "/x/y");
  assert(S(cmdline::resolve(cwd, "")) == cwd);
  assert(S(cmdline::resolve("/", "a b")) == "/a b");
  assert(S(cmdline::resolve(cwd, "~x")) == "/T-EMBED-AI/SCRIPTS/~x");

  assert(S(cmdline::pretty("/T-EMBED-AI")) == "~");
  assert(S(cmdline::pretty("/T-EMBED-AI/CHATS")) == "~/CHATS");
  assert(S(cmdline::pretty("/T-EMBED-AIX")) == "/T-EMBED-AIX");
  assert(S(cmdline::pretty("/")) == "/");

  char size[16];
  cmdline::formatSize(512, size, sizeof(size));
  assert(strcmp(size, "512 B") == 0);
  cmdline::formatSize(3482, size, sizeof(size));
  assert(strcmp(size, "3,4 KB") == 0);
  cmdline::formatSize(12ULL * 1024 * 1024, size, sizeof(size));
  assert(strcmp(size, "12 MB") == 0);
  cmdline::formatSize(1023ULL * 1024 + 900, size, sizeof(size));
  assert(strcmp(size, "1024 KB") == 0 || strcmp(size, "1,0 MB") == 0);
}

int main() {
  testCodeBlocks();
  testTokenize();
  testResolve();
  printf("terminal tests OK\n");
  return 0;
}
