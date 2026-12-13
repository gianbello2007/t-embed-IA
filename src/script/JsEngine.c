// QuickJS-ng engine of the script runner.
//
// Each run gets its own runtime and context (memory from the host: PSRAM on
// the board, limited to run->heap_bytes) and is torn down at the end.  The
// script sees standard ECMAScript plus:
//   console.log/info/debug/warn/error, print(), prompt()/input(), sleep(ms),
//   setTimeout/setInterval/clearTimeout/clearInterval (run by the event loop
//   below after the main code), fs.* (files, through the permission layer),
//   tembed.* (LEDs, permissions).
// The stop button and the time limit interrupt the interpreter through
// JS_SetInterruptHandler (an uncatchable error) and end the event loop.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quickjs.h"
#include "script/ScriptApi.h"

#define JS_MAX_FILE (1024 * 1024)
#define JS_MAX_TIMERS 64

typedef struct {
  size_t size;
  size_t pad;  // keeps the payload 8-byte aligned on 32-bit targets
} block_t;

typedef struct {
  int used;
  int id;
  uint32_t due;
  uint32_t interval;  // 0: one-shot
  JSValue fn;
  int argc;
  JSValue argv[4];
} js_timer_t;

static const script_host_t *g_host;
static int g_stop;
static size_t g_used;
static size_t g_peak;
static size_t g_limit;
static js_timer_t g_timers[JS_MAX_TIMERS];
static int g_next_timer_id;
static int g_unhandled;  // a promise rejection nobody handled

// ------------------------------------------------------------------ memory

static void *js_host_malloc(void *opaque, size_t size) {
  (void)opaque;
  if (g_used + size > g_limit + 64 * 1024) return NULL;  // hard stop past the soft limit
  block_t *b = (block_t *)g_host->alloc(g_host->ctx, size + sizeof(block_t));
  if (b == NULL) return NULL;
  b->size = size;
  g_used += size;
  if (g_used > g_peak) g_peak = g_used;
  return b + 1;
}

static void *js_host_calloc(void *opaque, size_t count, size_t size) {
  if (size != 0 && count > (size_t)-1 / size) return NULL;
  void *p = js_host_malloc(opaque, count * size);
  if (p != NULL) memset(p, 0, count * size);
  return p;
}

static void js_host_free(void *opaque, void *ptr) {
  (void)opaque;
  if (ptr == NULL) return;
  block_t *b = (block_t *)ptr - 1;
  g_used -= b->size;
  g_host->free(g_host->ctx, b);
}

static void *js_host_realloc(void *opaque, void *ptr, size_t size) {
  if (ptr == NULL) return js_host_malloc(opaque, size);
  if (size == 0) {
    js_host_free(opaque, ptr);
    return NULL;
  }
  block_t *b = (block_t *)ptr - 1;
  const size_t old = b->size;
  if (size > old && g_used + (size - old) > g_limit + 64 * 1024) return NULL;
  block_t *n = (block_t *)g_host->realloc(g_host->ctx, b, size + sizeof(block_t));
  if (n == NULL) return NULL;
  n->size = size;
  g_used = g_used - old + size;
  if (g_used > g_peak) g_peak = g_used;
  return n + 1;
}

static size_t js_host_usable(const void *ptr) {
  return ptr == NULL ? 0 : ((const block_t *)ptr - 1)->size;
}

static const JSMallocFunctions kMalloc = {
    js_host_calloc, js_host_malloc, js_host_free, js_host_realloc, js_host_usable,
};

// ------------------------------------------------------------------ helpers

static int js_interrupt(JSContext *ctx, void *opaque) {
  (void)ctx;
  (void)opaque;
  if (g_stop != SCRIPT_RUN) return 1;
  const int state = g_host->poll(g_host->ctx);
  if (state != SCRIPT_RUN) {
    g_stop = state;
    return 1;
  }
  return 0;
}

// After a wait in C (sleep, prompt) cut short by the stop button or the
// time limit: the same uncatchable error the interrupt handler raises.
static JSValue throw_stop(JSContext *ctx) {
  JS_ThrowInternalError(ctx, "interrupted");
  JSValue exc = JS_GetException(ctx);
  JS_SetUncatchableError(ctx, exc);
  return JS_Throw(ctx, exc);
}

static JSValue throw_fs(JSContext *ctx, int code, const char *path) {
  switch (code) {
    case SCRIPT_FS_NOT_FOUND:
      return JS_ThrowPlainError(ctx, "arquivo não encontrado: '%s'", path);
    case SCRIPT_FS_DENIED:
      return JS_ThrowPlainError(ctx,
                                "sem permissão para '%s' (o script só alcança a pasta dele e o que foi "
                                "autorizado antes de executar)",
                                path);
    case SCRIPT_FS_TOO_BIG:
      return JS_ThrowRangeError(ctx, "'%s' é grande demais para o script (máx. 1 MB)", path);
    case SCRIPT_FS_INVALID:
      return JS_ThrowTypeError(ctx, "nome inválido: '%s'", path);
    case SCRIPT_FS_IS_DIR:
      return JS_ThrowPlainError(ctx, "'%s' é uma pasta", path);
    default:
      return JS_ThrowPlainError(ctx, "erro de leitura/gravação no MicroSD: '%s'", path);
  }
}

static void set_fn(JSContext *ctx, JSValueConst obj, const char *name, JSCFunction *fn, int length) {
  JS_SetPropertyStr(ctx, obj, name, JS_NewCFunction(ctx, fn, name, length));
}

// ------------------------------------------------------------------ console

// __write(stream, text)
static JSValue js_write(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  int stream = SCRIPT_OUT;
  if (argc < 2 || JS_ToInt32(ctx, &stream, argv[0]) < 0) return JS_EXCEPTION;
  size_t len = 0;
  const char *text = JS_ToCStringLen(ctx, &len, argv[1]);
  if (text == NULL) return JS_EXCEPTION;
  g_host->write(g_host->ctx, stream == SCRIPT_ERR ? SCRIPT_ERR : SCRIPT_OUT, text, len);
  JS_FreeCString(ctx, text);
  return JS_UNDEFINED;
}

// prompt([text]) / input([text]) -> string, or null when cancelled.
static JSValue js_prompt(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  const char *prompt = "";
  const char *owned = NULL;
  size_t prompt_len = 0;
  if (argc > 0 && !JS_IsUndefined(argv[0])) {
    owned = JS_ToCStringLen(ctx, &prompt_len, argv[0]);
    if (owned == NULL) return JS_EXCEPTION;
    prompt = owned;
    g_host->write(g_host->ctx, SCRIPT_OUT, prompt, prompt_len);
    // prompt("Nome?") is written without a trailing space; keep the echoed
    // answer apart from it.
    if (prompt_len > 0 && prompt[prompt_len - 1] != ' ' && prompt[prompt_len - 1] != '\n') {
      g_host->write(g_host->ctx, SCRIPT_OUT, " ", 1);
    }
  }
  char answer[512];
  const int n = g_host->read_line(g_host->ctx, prompt, answer, sizeof(answer));
  if (owned != NULL) JS_FreeCString(ctx, owned);
  if (n < 0) {
    js_interrupt(ctx, NULL);
    if (g_stop != SCRIPT_RUN) return throw_stop(ctx);
    return JS_NULL;
  }
  g_host->write(g_host->ctx, SCRIPT_OUT, answer, (size_t)n);
  g_host->write(g_host->ctx, SCRIPT_OUT, "\n", 1);
  return JS_NewStringLen(ctx, answer, (size_t)n);
}

// sleep(ms): blocks this script (the stop button still works).
static JSValue js_sleep(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  double ms = 0;
  if (argc > 0 && JS_ToFloat64(ctx, &ms, argv[0]) < 0) return JS_EXCEPTION;
  if (ms > 0) g_host->sleep_ms(g_host->ctx, ms > 4e9 ? 4000000000u : (uint32_t)ms);
  js_interrupt(ctx, NULL);
  if (g_stop != SCRIPT_RUN) return throw_stop(ctx);
  return JS_UNDEFINED;
}

// ------------------------------------------------------------------ timers

static void free_timer(JSContext *ctx, js_timer_t *t) {
  JS_FreeValue(ctx, t->fn);
  for (int i = 0; i < t->argc; ++i) JS_FreeValue(ctx, t->argv[i]);
  memset(t, 0, sizeof(*t));
}

static JSValue add_timer(JSContext *ctx, int argc, JSValueConst *argv, int repeat) {
  if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "o primeiro argumento deve ser uma função");
  double ms = 0;
  if (argc > 1 && JS_ToFloat64(ctx, &ms, argv[1]) < 0) return JS_EXCEPTION;
  if (!(ms >= 0)) ms = 0;
  if (ms > 2e9) ms = 2e9;
  for (int i = 0; i < JS_MAX_TIMERS; ++i) {
    js_timer_t *t = &g_timers[i];
    if (t->used) continue;
    t->used = 1;
    t->id = ++g_next_timer_id;
    t->interval = repeat ? ((uint32_t)ms > 0 ? (uint32_t)ms : 1) : 0;
    t->due = g_host->ticks_ms(g_host->ctx) + (uint32_t)ms;
    t->fn = JS_DupValue(ctx, argv[0]);
    t->argc = argc > 2 ? (argc - 2 > 4 ? 4 : argc - 2) : 0;
    for (int a = 0; a < t->argc; ++a) t->argv[a] = JS_DupValue(ctx, argv[2 + a]);
    return JS_NewInt32(ctx, t->id);
  }
  return JS_ThrowRangeError(ctx, "temporizadores demais (máx. %d)", JS_MAX_TIMERS);
}

static JSValue js_set_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  return add_timer(ctx, argc, argv, 0);
}

static JSValue js_set_interval(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  return add_timer(ctx, argc, argv, 1);
}

static JSValue js_clear_timer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  int id = 0;
  if (argc < 1 || JS_ToInt32(ctx, &id, argv[0]) < 0) return JS_UNDEFINED;
  for (int i = 0; i < JS_MAX_TIMERS; ++i) {
    if (g_timers[i].used && g_timers[i].id == id) free_timer(ctx, &g_timers[i]);
  }
  return JS_UNDEFINED;
}

// ------------------------------------------------------------------ files

static JSValue js_fs_read(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  const char *path = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
  if (path == NULL) return JS_EXCEPTION;
  int binary = 0;
  if (argc > 1 && JS_IsString(argv[1])) {
    const char *enc = JS_ToCString(ctx, argv[1]);
    binary = enc != NULL && (strcmp(enc, "bytes") == 0 || strcmp(enc, "binary") == 0);
    if (enc != NULL) JS_FreeCString(ctx, enc);
  }
  int is_dir = 0;
  uint32_t size = 0;
  int rc = g_host->file_stat(g_host->ctx, path, &is_dir, &size);
  if (rc == SCRIPT_FS_OK && is_dir) rc = SCRIPT_FS_IS_DIR;
  if (rc == SCRIPT_FS_OK && size > JS_MAX_FILE) rc = SCRIPT_FS_TOO_BIG;
  char *buf = NULL;
  size_t got = 0;
  if (rc == SCRIPT_FS_OK) {
    buf = (char *)js_malloc(ctx, size + 1);
    if (buf == NULL) {
      JS_FreeCString(ctx, path);
      return JS_EXCEPTION;
    }
    rc = g_host->file_read(g_host->ctx, path, buf, size, &got);
  }
  if (rc < 0) {
    if (buf != NULL) js_free(ctx, buf);
    JSValue err = throw_fs(ctx, rc, path);
    JS_FreeCString(ctx, path);
    return err;
  }
  JS_FreeCString(ctx, path);
  JSValue out = binary ? JS_NewUint8ArrayCopy(ctx, (const uint8_t *)buf, got) : JS_NewStringLen(ctx, buf, got);
  js_free(ctx, buf);
  return out;
}

static JSValue fs_write_common(JSContext *ctx, int argc, JSValueConst *argv, int append) {
  const char *path = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
  if (path == NULL) return JS_EXCEPTION;
  const char *text = NULL;
  const uint8_t *data = NULL;
  size_t len = 0;
  if (argc > 1) {
    data = JS_GetUint8Array(ctx, &len, argv[1]);
    if (data == NULL) {
      JS_FreeValue(ctx, JS_GetException(ctx));  // not a Uint8Array: use its string form
      text = JS_ToCStringLen(ctx, &len, argv[1]);
      if (text == NULL) {
        JS_FreeCString(ctx, path);
        return JS_EXCEPTION;
      }
      data = (const uint8_t *)text;
    }
  }
  int rc = len > JS_MAX_FILE ? SCRIPT_FS_TOO_BIG
                             : g_host->file_write(g_host->ctx, path, (const char *)data, len, append);
  if (text != NULL) JS_FreeCString(ctx, text);
  JSValue out = rc < 0 ? throw_fs(ctx, rc, path) : JS_UNDEFINED;
  JS_FreeCString(ctx, path);
  return out;
}

static JSValue js_fs_write(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  return fs_write_common(ctx, argc, argv, 0);
}

static JSValue js_fs_append(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  return fs_write_common(ctx, argc, argv, 1);
}

// stat(path) -> {isDir, size} or null
static JSValue js_fs_stat(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  const char *path = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
  if (path == NULL) return JS_EXCEPTION;
  int is_dir = 0;
  uint32_t size = 0;
  const int rc = g_host->file_stat(g_host->ctx, path, &is_dir, &size);
  JSValue out;
  if (rc == SCRIPT_FS_NOT_FOUND) {
    out = JS_NULL;
  } else if (rc < 0) {
    out = throw_fs(ctx, rc, path);
  } else {
    out = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, out, "isDir", JS_NewBool(ctx, is_dir));
    JS_SetPropertyStr(ctx, out, "size", JS_NewNumber(ctx, size));
  }
  JS_FreeCString(ctx, path);
  return out;
}

typedef struct {
  JSContext *ctx;
  JSValue array;
  uint32_t count;
} list_state_t;

static void js_list_emit(void *user, const char *name, int is_dir, uint32_t size) {
  (void)is_dir;
  (void)size;
  list_state_t *s = (list_state_t *)user;
  JS_SetPropertyUint32(s->ctx, s->array, s->count++, JS_NewString(s->ctx, name));
}

static JSValue js_fs_list(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  const char *path = argc > 0 && !JS_IsUndefined(argv[0]) ? JS_ToCString(ctx, argv[0]) : NULL;
  if (argc > 0 && !JS_IsUndefined(argv[0]) && path == NULL) return JS_EXCEPTION;
  list_state_t state = {ctx, JS_NewArray(ctx), 0};
  const int rc = g_host->file_list(g_host->ctx, path != NULL ? path : ".", js_list_emit, &state);
  JSValue out = state.array;
  if (rc < 0) {
    JS_FreeValue(ctx, state.array);
    out = throw_fs(ctx, rc, path != NULL ? path : ".");
  }
  if (path != NULL) JS_FreeCString(ctx, path);
  return out;
}

static JSValue path_op(JSContext *ctx, int argc, JSValueConst *argv, int (*op)(void *, const char *)) {
  const char *path = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
  if (path == NULL) return JS_EXCEPTION;
  const int rc = op(g_host->ctx, path);
  JSValue out = rc < 0 ? throw_fs(ctx, rc, path) : JS_UNDEFINED;
  JS_FreeCString(ctx, path);
  return out;
}

static JSValue js_fs_remove(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  return path_op(ctx, argc, argv, g_host->file_remove);
}

static JSValue js_fs_mkdir(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  return path_op(ctx, argc, argv, g_host->file_mkdir);
}

// ------------------------------------------------------------------ LEDs

static JSValue led_result(JSContext *ctx, int rc) {
  if (rc == SCRIPT_FS_DENIED) return JS_ThrowPlainError(ctx, "sem permissão para os LEDs (autorize \"LEDs\" antes de executar)");
  if (rc < 0) return JS_ThrowRangeError(ctx, "LED inexistente");
  return JS_UNDEFINED;
}

static int color_args(JSContext *ctx, JSValueConst *argv, uint8_t out[3]) {
  for (int i = 0; i < 3; ++i) {
    int v = 0;
    if (JS_ToInt32(ctx, &v, argv[i]) < 0) return -1;
    if (v < 0 || v > 255) {
      JS_ThrowRangeError(ctx, "cor fora de 0..255");
      return -1;
    }
    out[i] = (uint8_t)v;
  }
  return 0;
}

static JSValue js_led(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  int index = 0;
  uint8_t c[3];
  if (argc < 4) return JS_ThrowTypeError(ctx, "uso: tembed.led(indice, r, g, b)");
  if (JS_ToInt32(ctx, &index, argv[0]) < 0 || color_args(ctx, argv + 1, c) < 0) return JS_EXCEPTION;
  if (index < 0) return JS_ThrowRangeError(ctx, "LED inexistente");
  return led_result(ctx, g_host->led_set(g_host->ctx, index, c[0], c[1], c[2]));
}

static JSValue js_leds(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  uint8_t c[3];
  if (argc < 3) return JS_ThrowTypeError(ctx, "uso: tembed.leds(r, g, b)");
  if (color_args(ctx, argv, c) < 0) return JS_EXCEPTION;
  return led_result(ctx, g_host->led_set(g_host->ctx, -1, c[0], c[1], c[2]));
}

static JSValue js_leds_off(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  (void)argc;
  (void)argv;
  return led_result(ctx, g_host->led_set(g_host->ctx, -1, 0, 0, 0));
}

static JSValue js_led_count(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  (void)argc;
  (void)argv;
  return JS_NewInt32(ctx, g_host->led_count(g_host->ctx));
}

static JSValue js_permissions(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  (void)argc;
  (void)argv;
  const int p = g_host->permissions(g_host->ctx);
  JSValue o = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, o, "read", JS_NewBool(ctx, (p & SCRIPT_PERM_READ) != 0));
  JS_SetPropertyStr(ctx, o, "write", JS_NewBool(ctx, (p & SCRIPT_PERM_WRITE) != 0));
  JS_SetPropertyStr(ctx, o, "leds", JS_NewBool(ctx, (p & SCRIPT_PERM_LEDS) != 0));
  return o;
}

// ------------------------------------------------------------------ setup

// console formatting and the Node-style fs aliases, in JavaScript.
static const char kPrelude[] =
    "(function (g) {\n"
    "  const write = g.__write; delete g.__write;\n"
    "  const fmt = (v, depth) => {\n"
    "    if (typeof v === 'string') return depth ? JSON.stringify(v) : v;\n"
    "    if (v instanceof Error) return v.name + ': ' + v.message;\n"
    "    if (typeof v === 'function') return '[Function ' + (v.name || 'anonymous') + ']';\n"
    "    if (typeof v === 'bigint') return v + 'n';\n"
    "    if (typeof v === 'symbol') return v.toString();\n"
    "    if (v && typeof v === 'object') {\n"
    "      if (v instanceof Map) return 'Map(' + v.size + ') ' + fmt([...v], 1);\n"
    "      if (v instanceof Set) return 'Set(' + v.size + ') ' + fmt([...v], 1);\n"
    "      try {\n"
    "        return JSON.stringify(v, (k, x) => typeof x === 'bigint' ? x + 'n' : x === undefined ? null : x);\n"
    "      } catch (e) { return String(v); }\n"
    "    }\n"
    "    return String(v);\n"
    "  };\n"
    "  const line = (stream) => (...a) => write(stream, a.map((v) => fmt(v, 0)).join(' ') + '\\n');\n"
    "  g.console = { log: line(0), info: line(0), debug: line(0), warn: line(1), error: line(1) };\n"
    "  g.print = line(0);\n"
    "  g.input = g.prompt;\n"
    "  const fs = g.fs;\n"
    "  fs.readFileSync = (p, enc) => fs.readFile(p, typeof enc === 'object' && enc ? enc.encoding : enc);\n"
    "  fs.writeFileSync = fs.writeFile; fs.appendFileSync = fs.appendFile;\n"
    "  fs.exists = (p) => fs.stat(p) !== null; fs.existsSync = fs.exists;\n"
    "  fs.readdir = fs.list; fs.readdirSync = fs.list;\n"
    "  fs.unlink = fs.remove; fs.unlinkSync = fs.remove; fs.mkdirSync = fs.mkdir;\n"
    "  fs.statSync = (p) => {\n"
    "    const s = fs.stat(p);\n"
    "    if (s === null) throw new Error('arquivo não encontrado: ' + p);\n"
    "    return { size: s.size, isDirectory: () => s.isDir, isFile: () => !s.isDir };\n"
    "  };\n"
    "})(globalThis);\n";

static int install(JSContext *ctx) {
  JSValue global = JS_GetGlobalObject(ctx);
  set_fn(ctx, global, "__write", js_write, 2);
  set_fn(ctx, global, "prompt", js_prompt, 1);
  set_fn(ctx, global, "sleep", js_sleep, 1);
  set_fn(ctx, global, "setTimeout", js_set_timeout, 2);
  set_fn(ctx, global, "setInterval", js_set_interval, 2);
  set_fn(ctx, global, "clearTimeout", js_clear_timer, 1);
  set_fn(ctx, global, "clearInterval", js_clear_timer, 1);

  JSValue fs = JS_NewObject(ctx);
  set_fn(ctx, fs, "readFile", js_fs_read, 2);
  set_fn(ctx, fs, "writeFile", js_fs_write, 2);
  set_fn(ctx, fs, "appendFile", js_fs_append, 2);
  set_fn(ctx, fs, "stat", js_fs_stat, 1);
  set_fn(ctx, fs, "list", js_fs_list, 1);
  set_fn(ctx, fs, "remove", js_fs_remove, 1);
  set_fn(ctx, fs, "mkdir", js_fs_mkdir, 1);
  JS_SetPropertyStr(ctx, global, "fs", fs);

  JSValue tembed = JS_NewObject(ctx);
  set_fn(ctx, tembed, "led", js_led, 4);
  set_fn(ctx, tembed, "leds", js_leds, 3);
  set_fn(ctx, tembed, "ledsOff", js_leds_off, 0);
  set_fn(ctx, tembed, "ledCount", js_led_count, 0);
  set_fn(ctx, tembed, "permissions", js_permissions, 0);
  JS_SetPropertyStr(ctx, global, "tembed", tembed);
  JS_FreeValue(ctx, global);

  JSValue r = JS_Eval(ctx, kPrelude, sizeof(kPrelude) - 1, "<tembed>", JS_EVAL_TYPE_GLOBAL);
  const int ok = !JS_IsException(r);
  JS_FreeValue(ctx, r);
  return ok;
}

static void rejection_tracker(JSContext *ctx, JSValueConst promise, JSValueConst reason, bool is_handled,
                              void *opaque) {
  (void)ctx;
  (void)promise;
  (void)reason;
  (void)opaque;
  g_unhandled += is_handled ? -1 : 1;
}

// ------------------------------------------------------------------ errors

static void copy_line(char *out, size_t cap, const char *text) {
  size_t len = strcspn(text, "\n");
  if (len >= cap) {
    len = cap - 1;
    while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) --len;
  }
  memcpy(out, text, len);
  out[len] = '\0';
}

// Finds "<name>:<line>" in a stack trace.
static int line_from_stack(const char *stack, const char *name) {
  const size_t n = strlen(name);
  for (const char *p = strstr(stack, name); p != NULL; p = strstr(p + 1, name)) {
    if (p[n] == ':' && p[n + 1] >= '0' && p[n + 1] <= '9') return atoi(p + n + 1);
  }
  return 0;
}

static void report(JSContext *ctx, JSValue exc, const char *name, script_result_t *result, const char *prefix) {
  const char *text = JS_ToCString(ctx, exc);
  const char *summary = text != NULL ? text : "erro";
  char line[200];
  snprintf(line, sizeof(line), "%s%s\n", prefix, summary);
  g_host->write(g_host->ctx, SCRIPT_ERR, line, strlen(line));
  copy_line(result->error, sizeof(result->error), summary);
  if (JS_IsError(exc)) {
    JSValue stack = JS_GetPropertyStr(ctx, exc, "stack");
    if (JS_IsString(stack)) {
      size_t len = 0;
      const char *s = JS_ToCStringLen(ctx, &len, stack);
      if (s != NULL) {
        g_host->write(g_host->ctx, SCRIPT_ERR, s, len);
        if (len > 0 && s[len - 1] != '\n') g_host->write(g_host->ctx, SCRIPT_ERR, "\n", 1);
        result->error_line = line_from_stack(s, name);
        JS_FreeCString(ctx, s);
      }
    }
    JS_FreeValue(ctx, stack);
  }
  if (text != NULL) JS_FreeCString(ctx, text);
  result->status = SCRIPT_ERROR;
}

// Handles an exception left in the context.  Returns 1 when the run must end.
static int take_exception(JSContext *ctx, const char *name, script_result_t *result) {
  JSValue exc = JS_GetException(ctx);
  if (g_stop != SCRIPT_RUN) {
    result->status = g_stop == SCRIPT_TIME_UP ? SCRIPT_TIMEOUT : SCRIPT_STOPPED;
  } else if (JS_IsUncatchableError(exc)) {
    result->status = SCRIPT_ERROR;
    report(ctx, exc, name, result, "");
  } else {
    report(ctx, exc, name, result, "Uncaught ");
  }
  JS_FreeValue(ctx, exc);
  return 1;
}

// ------------------------------------------------------------------ run

static int run_jobs(JSRuntime *rt, const char *name, script_result_t *result) {
  while (JS_IsJobPending(rt)) {
    JSContext *job_ctx = NULL;
    if (JS_ExecutePendingJob(rt, &job_ctx) < 0) return take_exception(job_ctx, name, result);
    if (g_stop != SCRIPT_RUN) {
      result->status = g_stop == SCRIPT_TIME_UP ? SCRIPT_TIMEOUT : SCRIPT_STOPPED;
      return 1;
    }
  }
  return 0;
}

// Promise jobs and timers until nothing is left, an error or a stop.
static void event_loop(JSContext *ctx, JSRuntime *rt, const char *name, script_result_t *result) {
  for (;;) {
    if (run_jobs(rt, name, result)) return;
    js_timer_t *next = NULL;
    for (int i = 0; i < JS_MAX_TIMERS; ++i) {
      js_timer_t *t = &g_timers[i];
      if (t->used && (next == NULL || (int32_t)(t->due - next->due) < 0)) next = t;
    }
    if (next == NULL) return;
    const uint32_t now = g_host->ticks_ms(g_host->ctx);
    if ((int32_t)(next->due - now) > 0) g_host->sleep_ms(g_host->ctx, next->due - now);
    js_interrupt(ctx, NULL);
    if (g_stop != SCRIPT_RUN) {
      result->status = g_stop == SCRIPT_TIME_UP ? SCRIPT_TIMEOUT : SCRIPT_STOPPED;
      return;
    }
    if ((int32_t)(next->due - g_host->ticks_ms(g_host->ctx)) > 0) continue;  // woke early

    // Copy before calling: the callback may clear or add timers.
    JSValue fn = JS_DupValue(ctx, next->fn);
    JSValue argv[4];
    const int argc = next->argc;
    for (int a = 0; a < argc; ++a) argv[a] = JS_DupValue(ctx, next->argv[a]);
    if (next->interval != 0) {
      next->due += next->interval;
    } else {
      free_timer(ctx, next);
    }
    JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, argc, argv);
    JS_FreeValue(ctx, fn);
    for (int a = 0; a < argc; ++a) JS_FreeValue(ctx, argv[a]);
    if (JS_IsException(r)) {
      take_exception(ctx, name, result);
      return;
    }
    JS_FreeValue(ctx, r);
  }
}

void script_js_run(const script_run_t *run, script_result_t *result) {
  memset(result, 0, sizeof(*result));
  g_host = run->host;
  g_stop = SCRIPT_RUN;
  g_used = 0;
  g_peak = 0;
  g_limit = run->heap_bytes;
  g_next_timer_id = 0;
  g_unhandled = 0;
  memset(g_timers, 0, sizeof(g_timers));
  const char *name = run->name != NULL ? run->name : "script.js";

  JSRuntime *rt = JS_NewRuntime2(&kMalloc, NULL);
  JSContext *ctx = rt != NULL ? JS_NewContext(rt) : NULL;
  if (ctx == NULL) {
    if (rt != NULL) JS_FreeRuntime(rt);
    result->status = SCRIPT_NO_MEMORY;
    snprintf(result->error, sizeof(result->error), "sem memória para o interpretador JavaScript");
    g_host = NULL;
    return;
  }
  JS_SetMemoryLimit(rt, run->heap_bytes);
  JS_SetMaxStackSize(rt, run->stack_bytes);
  JS_UpdateStackTop(rt);
  JS_SetInterruptHandler(rt, js_interrupt, NULL);
  JS_SetHostPromiseRejectionTracker(rt, rejection_tracker, NULL);

  if (!install(ctx)) {
    take_exception(ctx, "<tembed>", result);
  } else {
    // JS_Eval needs a NUL-terminated buffer; the source need not be one.
    char *copy = (char *)g_host->alloc(g_host->ctx, run->length + 1);
    if (copy == NULL) {
      result->status = SCRIPT_NO_MEMORY;
      snprintf(result->error, sizeof(result->error), "sem memória para o código");
    } else {
      memcpy(copy, run->source, run->length);
      copy[run->length] = '\0';
    }
    if (result->status == SCRIPT_OK) {
      JSValue r = JS_Eval(ctx, copy, run->length, name, JS_EVAL_TYPE_GLOBAL);
      if (JS_IsException(r)) {
        take_exception(ctx, name, result);
      } else {
        JS_FreeValue(ctx, r);
        event_loop(ctx, rt, name, result);
        if (result->status == SCRIPT_OK && g_unhandled > 0) {
          static const char kMsg[] = "Uncaught (in promise): uma Promise foi rejeitada sem tratamento\n";
          g_host->write(g_host->ctx, SCRIPT_ERR, kMsg, sizeof(kMsg) - 1);
          result->status = SCRIPT_ERROR;
          snprintf(result->error, sizeof(result->error), "Promise rejeitada sem tratamento");
        }
      }
    }
    if (copy != NULL) g_host->free(g_host->ctx, copy);
  }

  for (int i = 0; i < JS_MAX_TIMERS; ++i) {
    if (g_timers[i].used) free_timer(ctx, &g_timers[i]);
  }
  result->heap_peak = g_peak;
  JS_FreeContext(ctx);
  JS_FreeRuntime(rt);
  g_host = NULL;
}

const char *script_js_version(void) {
  static char version[32];
  snprintf(version, sizeof(version), "QuickJS-ng %s", JS_GetVersion());
  return version;
}
