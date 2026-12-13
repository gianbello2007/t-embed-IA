// Host tests: which MicroSD paths a script may touch (ScriptSandbox).
#include <cassert>
#include <cstdio>
#include <string>

#include "script/ScriptApi.h"
#include "script/ScriptSandbox.h"

static std::string S(const PString& p) { return std::string(p.data(), p.size()); }

static std::string norm(const char* base, const char* path) {
  PString out;
  if (!ScriptSandbox::normalize(base, path, out)) return "<fora>";
  return S(out);
}

static void testNormalize() {
  assert(norm("/A/B", "c.py") == "/A/B/c.py");
  assert(norm("/A/B", "./c.py") == "/A/B/c.py");
  assert(norm("/A/B", "sub//d.txt") == "/A/B/sub/d.txt");
  assert(norm("/A/B", "../C/x") == "/A/C/x");
  assert(norm("/A/B", "/Z/y") == "/Z/y");
  assert(norm("/A/B", "../../..") == "<fora>");
  assert(norm("/", "..") == "<fora>");
  assert(norm("/A", "..") == "/");
  assert(norm("/A", "") == "<fora>");
  assert(norm("/A/B/", "x/./y/../z") == "/A/B/x/z");
}

static void testUsableFolder() {
  assert(ScriptSandbox::usableFolder("/T-EMBED-AI/SCRIPTS/PYTHON"));
  assert(ScriptSandbox::usableFolder("/T-EMBED-AI/PROJECTS/app"));
  assert(ScriptSandbox::usableFolder("/meus"));
  assert(!ScriptSandbox::usableFolder("/"));
  assert(!ScriptSandbox::usableFolder("/T-EMBED-AI"));
  assert(!ScriptSandbox::usableFolder("/T-EMBED-AI/CONFIG"));
  assert(!ScriptSandbox::usableFolder("/T-EMBED-AI/CONFIG/x"));
  assert(!ScriptSandbox::usableFolder("/T-EMBED-AI/TEMP"));
  assert(!ScriptSandbox::usableFolder("/T-EMBED-AI/ASSETS/img"));
  assert(!ScriptSandbox::usableFolder(""));
  assert(!ScriptSandbox::usableFolder(nullptr));
  assert(!ScriptSandbox::usableFolder("relativo"));
  // A name that only starts like a system folder is fine.
  assert(ScriptSandbox::usableFolder("/T-EMBED-AI/CONFIGS"));
}

static void testConfigure() {
  ScriptSandbox box;
  box.configure("/T-EMBED-AI/SCRIPTS/PYTHON/jogo", "/T-EMBED-AI/SCRIPTS/PYTHON", ScriptSandbox::Files::kRead);
  assert(S(box.root()) == "/T-EMBED-AI/SCRIPTS/PYTHON/jogo");
  // Card root, the app folder and system folders fall back to the language folder.
  for (const char* folder : {"/", "/T-EMBED-AI", "/T-EMBED-AI/CONFIG", "/T-EMBED-AI/TEMP/x", "", "../x"}) {
    box.configure(folder, "/T-EMBED-AI/SCRIPTS/JAVASCRIPT", ScriptSandbox::Files::kRead);
    assert(S(box.root()) == "/T-EMBED-AI/SCRIPTS/JAVASCRIPT");
  }
  box.configure(nullptr, "/T-EMBED-AI/SCRIPTS/PYTHON", ScriptSandbox::Files::kNone);
  assert(S(box.root()) == "/T-EMBED-AI/SCRIPTS/PYTHON");
  // Trailing slashes and dots are cleaned.
  box.configure("/T-EMBED-AI/SCRIPTS/PYTHON/./a/", "/x", ScriptSandbox::Files::kRead);
  assert(S(box.root()) == "/T-EMBED-AI/SCRIPTS/PYTHON/a");
}

static void testPermissions() {
  ScriptSandbox box;
  PString out;
  const char* root = "/T-EMBED-AI/SCRIPTS/PYTHON";

  box.configure(root, root, ScriptSandbox::Files::kNone);
  assert(box.resolve("dados.txt", false, out) == SCRIPT_FS_DENIED);
  assert(box.resolve("dados.txt", true, out) == SCRIPT_FS_DENIED);
  // Imports read inside the folder whatever the permission.
  assert(box.resolveImport("util.py", out) == SCRIPT_FS_OK);
  assert(S(out) == "/T-EMBED-AI/SCRIPTS/PYTHON/util.py");
  assert(box.resolveImport("../segredo.py", out) == SCRIPT_FS_DENIED);

  box.configure(root, root, ScriptSandbox::Files::kRead);
  assert(box.resolve("dados.txt", false, out) == SCRIPT_FS_OK);
  assert(S(out) == "/T-EMBED-AI/SCRIPTS/PYTHON/dados.txt");
  assert(box.resolve("dados.txt", true, out) == SCRIPT_FS_DENIED);
  assert(box.resolve(".", false, out) == SCRIPT_FS_OK);  // listing the folder
  assert(S(out) == root);

  box.configure(root, root, ScriptSandbox::Files::kReadWrite);
  assert(box.resolve("saida/log.txt", true, out) == SCRIPT_FS_OK);
  assert(S(out) == "/T-EMBED-AI/SCRIPTS/PYTHON/saida/log.txt");
  assert(box.resolve(".", true, out) == SCRIPT_FS_DENIED);  // never the folder itself
  assert(box.resolve("/T-EMBED-AI/SCRIPTS/PYTHON/x.txt", true, out) == SCRIPT_FS_OK);
}

static void testEscapes() {
  ScriptSandbox box;
  PString out;
  box.configure("/T-EMBED-AI/SCRIPTS/PYTHON/app", "/T-EMBED-AI/SCRIPTS/PYTHON", ScriptSandbox::Files::kReadWrite);
  const char* outside[] = {
      "../outro.py",
      "../../CONFIG/wifi.json",
      "/T-EMBED-AI/CONFIG/ai.json",
      "/",
      "/T-EMBED-AI/SCRIPTS/PYTHON/app2/x",  // sibling with the same prefix
      "sub/../../x",
      "../app/../../x",
  };
  for (const char* path : outside) {
    assert(box.resolve(path, false, out) == SCRIPT_FS_DENIED);
    assert(box.resolve(path, true, out) == SCRIPT_FS_DENIED);
    assert(box.resolveImport(path, out) == SCRIPT_FS_DENIED);
  }
  // Climbing out and back in is still inside.
  assert(box.resolve("../app/dados.txt", false, out) == SCRIPT_FS_OK);
  assert(S(out) == "/T-EMBED-AI/SCRIPTS/PYTHON/app/dados.txt");
  // Names the card cannot hold are refused, not mangled.
  for (const char* bad : {"a:b.txt", "x*.py", "pasta/nome?", "aspas\".txt", "fim.", "fim ", ""}) {
    assert(box.resolve(bad, true, out) == SCRIPT_FS_INVALID);
  }
  assert(box.resolve(nullptr, false, out) == SCRIPT_FS_INVALID);
  // A refused path leaves the output untouched.
  out.assign("intacto");
  assert(box.resolve("../x", false, out) == SCRIPT_FS_DENIED);
  assert(S(out) == "intacto");
}

int main() {
  testNormalize();
  testUsableFolder();
  testConfigure();
  testPermissions();
  testEscapes();
  std::puts("script sandbox: ok");
  return 0;
}
