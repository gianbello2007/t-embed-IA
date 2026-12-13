// MicroPython engine of the script runner.
//
// Each run starts a fresh interpreter on a GC heap from the host (PSRAM on
// the board), runs the script and tears everything down.  What the script
// can reach on the board comes from three places, all going through the
// host's permission checks:
//   - `tembed`: input(), LEDs, permissions() and the file primitives;
//   - `time`: sleep, ticks, wall clock (MicroPython-style names);
//   - `os` (listdir, remove, mkdir, stat, getcwd, os.path helpers) and the
//     built-in open(), written in Python on top of `tembed` (kPrelude).
// The stop button and the time limit abort the VM from tembed_py_poll(),
// which mpconfigport.h hooks into the bytecode loop.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "py/builtin.h"
#include "py/compile.h"
#include "py/gc.h"
#include "py/lexer.h"
#include "py/mperrno.h"
#include "py/mphal.h"
#include "py/mpstate.h"
#include "py/nlr.h"
#include "py/obj.h"
#include "py/objmodule.h"
#include "py/objstr.h"
#include "py/parse.h"
#include "py/runtime.h"
#include "py/stackctrl.h"
#include "script/ScriptApi.h"

#if !defined(__XTENSA__)
#include "shared/runtime/gchelper.h"
#endif

// Largest file a script may read or write in one piece.
#define TEMBED_PY_MAX_FILE (1024 * 1024)

static const script_host_t *g_host;
static int g_stop;  // SCRIPT_RUN, or why the VM is being aborted
static size_t g_heap_peak;
static mp_obj_t g_tembed;  // the tembed module (kept alive by sys.modules)

// ------------------------------------------------------------------ port hooks

void mp_hal_stdout_tx_strn_cooked(const char *str, size_t len) {
  if (g_host != NULL) g_host->write(g_host->ctx, SCRIPT_OUT, str, len);
}

static void err_strn(void *env, const char *str, size_t len) {
  (void)env;
  if (g_host != NULL) g_host->write(g_host->ctx, SCRIPT_ERR, str, len);
}
static const mp_print_t err_print = {NULL, err_strn};

uint32_t tembed_py_random_seed(void) {
  return g_host != NULL ? g_host->random(g_host->ctx) : 0x5EED1234u;
}

void tembed_py_poll(void) {
  if (g_host == NULL || g_stop != SCRIPT_RUN) return;
  const int state = g_host->poll(g_host->ctx);
  if (state != SCRIPT_RUN) {
    g_stop = state;
    mp_sched_vm_abort();
  }
}

// After a wait in C (sleep, input): abort now if the run is being stopped.
static void check_stop(void) {
  tembed_py_poll();
  if (g_stop != SCRIPT_RUN) mp_handle_pending(MP_HANDLE_PENDING_CALLBACKS_AND_EXCEPTIONS);
}

static void note_heap(void) {
  gc_info_t info;
  gc_info(&info);
  if (info.used > g_heap_peak) g_heap_peak = info.used;
}

#if defined(__XTENSA__)
// Same technique as the official esp32 port: nest deep enough that every
// register window is spilled to the stack, then scan the stack.
static void gc_collect_inner(volatile unsigned int level) {
  if (level < 64 / 8) {
    gc_collect_inner(level + 1);
  } else {
    volatile uint32_t sp;
    __asm__ volatile("mov %0, a1" : "=r"(sp));
    gc_collect_root((void **)sp, ((uintptr_t)MP_STATE_THREAD(stack_top) - sp) / sizeof(uint32_t));
  }
}
#endif

void gc_collect(void) {
  note_heap();
  gc_collect_start();
#if defined(__XTENSA__)
  gc_collect_inner(0);
#else
  gc_helper_collect_regs_and_stack();
#endif
  gc_collect_end();
}

MP_NORETURN void nlr_jump_fail(void *val) {
  (void)val;
  if (g_host != NULL) {
    static const char kMsg[] = "\nerro interno do MicroPython (exceção sem tratador)\n";
    g_host->write(g_host->ctx, SCRIPT_ERR, kMsg, sizeof(kMsg) - 1);
  }
  abort();
}

// ------------------------------------------------------------------ errors

static MP_NORETURN void raise_fs(int code, const char *path) {
  switch (code) {
    case SCRIPT_FS_NOT_FOUND:
      mp_raise_OSError_with_filename(MP_ENOENT, path);
    case SCRIPT_FS_DENIED:
      mp_raise_msg_varg(&mp_type_OSError,
                        MP_ERROR_TEXT("sem permissão para '%s' (o script só alcança a pasta dele e o que foi "
                                      "autorizado antes de executar)"),
                        path);
    case SCRIPT_FS_TOO_BIG:
      mp_raise_msg_varg(&mp_type_OSError, MP_ERROR_TEXT("'%s' é grande demais para o script (máx. 1 MB)"), path);
    case SCRIPT_FS_INVALID:
      mp_raise_msg_varg(&mp_type_OSError, MP_ERROR_TEXT("nome inválido: '%s'"), path);
    case SCRIPT_FS_IS_DIR:
      mp_raise_OSError_with_filename(MP_EISDIR, path);
    default:
      mp_raise_msg_varg(&mp_type_OSError, MP_ERROR_TEXT("erro de leitura/gravação no MicroSD: '%s'"), path);
  }
}

// ------------------------------------------------------------------ input()

static mp_obj_t py_input(size_t n_args, const mp_obj_t *args) {
  const char *prompt = "";
  vstr_t shown;
  vstr_init(&shown, 32);
  if (n_args == 1) {
    mp_print_t print;
    vstr_t text;
    vstr_init_print(&text, 32, &print);
    mp_obj_print_helper(&print, args[0], PRINT_STR);
    // Echo the prompt in the console like a terminal does.
    mp_hal_stdout_tx_strn_cooked(text.buf, text.len);
    vstr_add_strn(&shown, text.buf, text.len);
    vstr_clear(&text);
  }
  prompt = vstr_null_terminated_str(&shown);
  char *answer = m_new(char, 512);
  const int n = g_host->read_line(g_host->ctx, prompt, answer, 512);
  vstr_clear(&shown);
  if (n < 0) {
    m_del(char, answer, 512);
    check_stop();
    mp_raise_type(&mp_type_EOFError);
  }
  mp_hal_stdout_tx_strn_cooked(answer, (size_t)n);
  mp_hal_stdout_tx_strn_cooked("\n", 1);
  mp_obj_t result = mp_obj_new_str(answer, (size_t)n);
  m_del(char, answer, 512);
  return result;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(py_input_obj, 0, 1, py_input);

// ------------------------------------------------------------------ LEDs

static uint8_t color_part(mp_obj_t value) {
  mp_int_t v = mp_obj_get_int(value);
  if (v < 0 || v > 255) mp_raise_ValueError(MP_ERROR_TEXT("cor fora de 0..255"));
  return (uint8_t)v;
}

static void led_result(int code) {
  if (code == SCRIPT_FS_DENIED) {
    mp_raise_msg(&mp_type_OSError,
                 MP_ERROR_TEXT("sem permissão para os LEDs (autorize \"LEDs\" antes de executar)"));
  }
  if (code < 0) mp_raise_ValueError(MP_ERROR_TEXT("LED inexistente"));
}

static mp_obj_t py_led(size_t n_args, const mp_obj_t *args) {
  (void)n_args;
  led_result(g_host->led_set(g_host->ctx, (int)mp_obj_get_int(args[0]), color_part(args[1]),
                             color_part(args[2]), color_part(args[3])));
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(py_led_obj, 4, 4, py_led);

static mp_obj_t py_leds(mp_obj_t r, mp_obj_t g, mp_obj_t b) {
  led_result(g_host->led_set(g_host->ctx, -1, color_part(r), color_part(g), color_part(b)));
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(py_leds_obj, py_leds);

static mp_obj_t py_leds_off(void) {
  led_result(g_host->led_set(g_host->ctx, -1, 0, 0, 0));
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(py_leds_off_obj, py_leds_off);

static mp_obj_t py_led_count(void) {
  return MP_OBJ_NEW_SMALL_INT(g_host->led_count(g_host->ctx));
}
static MP_DEFINE_CONST_FUN_OBJ_0(py_led_count_obj, py_led_count);

static mp_obj_t py_permissions(void) {
  const int p = g_host->permissions(g_host->ctx);
  mp_obj_t dict = mp_obj_new_dict(3);
  mp_obj_dict_store(dict, mp_obj_new_str("read", 4), mp_obj_new_bool(p & SCRIPT_PERM_READ));
  mp_obj_dict_store(dict, mp_obj_new_str("write", 5), mp_obj_new_bool(p & SCRIPT_PERM_WRITE));
  mp_obj_dict_store(dict, mp_obj_new_str("leds", 4), mp_obj_new_bool(p & SCRIPT_PERM_LEDS));
  return dict;
}
static MP_DEFINE_CONST_FUN_OBJ_0(py_permissions_obj, py_permissions);

// ------------------------------------------------------------------ files

// _read(path, binary) -> str | bytes
static mp_obj_t py_read(mp_obj_t path_in, mp_obj_t binary_in) {
  const char *path = mp_obj_str_get_str(path_in);
  int is_dir = 0;
  uint32_t size = 0;
  int rc = g_host->file_stat(g_host->ctx, path, &is_dir, &size);
  if (rc < 0) raise_fs(rc, path);
  if (is_dir) raise_fs(SCRIPT_FS_IS_DIR, path);
  if (size > TEMBED_PY_MAX_FILE) raise_fs(SCRIPT_FS_TOO_BIG, path);
  vstr_t vstr;
  vstr_init_len(&vstr, size);
  size_t got = 0;
  rc = g_host->file_read(g_host->ctx, path, vstr.buf, size, &got);
  if (rc < 0) {
    vstr_clear(&vstr);
    raise_fs(rc, path);
  }
  vstr.len = got;
  if (mp_obj_is_true(binary_in)) return mp_obj_new_bytes_from_vstr(&vstr);
  return mp_obj_new_str_from_vstr(&vstr);  // raises UnicodeError on bad UTF-8
}
static MP_DEFINE_CONST_FUN_OBJ_2(py_read_obj, py_read);

// _write(path, data, append): data is str or bytes-like.
static mp_obj_t py_write(mp_obj_t path_in, mp_obj_t data_in, mp_obj_t append_in) {
  const char *path = mp_obj_str_get_str(path_in);
  mp_buffer_info_t buf;
  if (mp_obj_is_str(data_in)) {
    size_t len;
    buf.buf = (void *)mp_obj_str_get_data(data_in, &len);
    buf.len = len;
  } else {
    mp_get_buffer_raise(data_in, &buf, MP_BUFFER_READ);
  }
  if (buf.len > TEMBED_PY_MAX_FILE) raise_fs(SCRIPT_FS_TOO_BIG, path);
  const int rc = g_host->file_write(g_host->ctx, path, (const char *)buf.buf, buf.len, mp_obj_is_true(append_in));
  if (rc < 0) raise_fs(rc, path);
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(py_write_obj, py_write);

// _stat(path) -> (is_dir, size) or None when it does not exist.
static mp_obj_t py_stat(mp_obj_t path_in) {
  const char *path = mp_obj_str_get_str(path_in);
  int is_dir = 0;
  uint32_t size = 0;
  const int rc = g_host->file_stat(g_host->ctx, path, &is_dir, &size);
  if (rc == SCRIPT_FS_NOT_FOUND) return mp_const_none;
  if (rc < 0) raise_fs(rc, path);
  mp_obj_t items[2] = {mp_obj_new_bool(is_dir), mp_obj_new_int_from_uint(size)};
  return mp_obj_new_tuple(2, items);
}
static MP_DEFINE_CONST_FUN_OBJ_1(py_stat_obj, py_stat);

static void list_emit(void *user, const char *name, int is_dir, uint32_t size) {
  (void)is_dir;
  (void)size;
  mp_obj_list_append(MP_OBJ_FROM_PTR(user), mp_obj_new_str(name, strlen(name)));
}

static mp_obj_t py_listdir(size_t n_args, const mp_obj_t *args) {
  const char *path = n_args > 0 ? mp_obj_str_get_str(args[0]) : ".";
  mp_obj_t list = mp_obj_new_list(0, NULL);
  const int rc = g_host->file_list(g_host->ctx, path, list_emit, MP_OBJ_TO_PTR(list));
  if (rc < 0) raise_fs(rc, path);
  return list;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(py_listdir_obj, 0, 1, py_listdir);

static mp_obj_t py_remove(mp_obj_t path_in) {
  const char *path = mp_obj_str_get_str(path_in);
  const int rc = g_host->file_remove(g_host->ctx, path);
  if (rc < 0) raise_fs(rc, path);
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(py_remove_obj, py_remove);

static mp_obj_t py_mkdir(mp_obj_t path_in) {
  const char *path = mp_obj_str_get_str(path_in);
  const int rc = g_host->file_mkdir(g_host->ctx, path);
  if (rc < 0) raise_fs(rc, path);
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(py_mkdir_obj, py_mkdir);

// Built-in open() and io.open(): forwards to tembed._open (kPrelude).
mp_obj_t mp_builtin_open(size_t n_args, const mp_obj_t *args, mp_map_t *kwargs) {
  mp_obj_t fn = mp_load_attr(g_tembed, qstr_from_str("_open"));
  size_t n_kw = kwargs != NULL ? kwargs->used : 0;
  if (n_args > 8 || n_kw > 8) mp_raise_TypeError(MP_ERROR_TEXT("argumentos demais para open()"));
  mp_obj_t all[8 + 2 * 8];
  for (size_t i = 0; i < n_args; ++i) all[i] = args[i];
  size_t k = 0;
  for (size_t i = 0; kwargs != NULL && i < kwargs->alloc; ++i) {
    if (mp_map_slot_is_filled(kwargs, i)) {
      all[n_args + 2 * k] = kwargs->table[i].key;
      all[n_args + 2 * k + 1] = kwargs->table[i].value;
      ++k;
    }
  }
  return mp_call_function_n_kw(fn, n_args, k, all);
}
MP_DEFINE_CONST_FUN_OBJ_KW(mp_builtin_open_obj, 1, mp_builtin_open);

// Python imports read .py files of the script folder through the host.
mp_import_stat_t mp_import_stat(const char *path) {
  int is_dir = 0;
  if (g_host == NULL || g_host->import_stat(g_host->ctx, path, &is_dir) < 0) return MP_IMPORT_STAT_NO_EXIST;
  return is_dir ? MP_IMPORT_STAT_DIR : MP_IMPORT_STAT_FILE;
}

mp_lexer_t *mp_lexer_new_from_file(qstr filename) {
  const char *path = qstr_str(filename);
  int is_dir = 0;
  if (g_host->import_stat(g_host->ctx, path, &is_dir) < 0 || is_dir) {
    mp_raise_OSError_with_filename(MP_ENOENT, path);
  }
  // Modules are small: read up to 256 KB.
  const size_t cap = 256 * 1024;
  char *buf = m_new(char, cap);
  size_t len = 0;
  const int rc = g_host->import_read(g_host->ctx, path, buf, cap, &len);
  if (rc < 0) {
    m_del(char, buf, cap);
    raise_fs(rc, path);
  }
  buf = m_renew(char, buf, cap, len > 0 ? len : 1);
  return mp_lexer_new_from_str_len(filename, buf, len, len > 0 ? len : 1);
}

// ------------------------------------------------------------------ time

#define TICKS_PERIOD (1UL << 30)

static void wait_ms(mp_int_t ms) {
  if (ms > 0) g_host->sleep_ms(g_host->ctx, (uint32_t)ms);
  check_stop();
}

static mp_obj_t time_sleep(mp_obj_t seconds) {
  const mp_float_t s = mp_obj_get_float(seconds);
  if (s < 0) mp_raise_ValueError(MP_ERROR_TEXT("tempo negativo"));
  wait_ms((mp_int_t)(s * 1000 + 0.5));
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(time_sleep_obj, time_sleep);

static mp_obj_t time_sleep_ms(mp_obj_t ms) {
  wait_ms(mp_obj_get_int(ms));
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(time_sleep_ms_obj, time_sleep_ms);

static mp_obj_t time_sleep_us(mp_obj_t us) {
  const mp_int_t v = mp_obj_get_int(us);
  wait_ms(v <= 0 ? 0 : (v + 999) / 1000);
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(time_sleep_us_obj, time_sleep_us);

static mp_obj_t time_ticks_ms(void) {
  return MP_OBJ_NEW_SMALL_INT(g_host->ticks_ms(g_host->ctx) & (TICKS_PERIOD - 1));
}
static MP_DEFINE_CONST_FUN_OBJ_0(time_ticks_ms_obj, time_ticks_ms);

static mp_obj_t time_ticks_diff(mp_obj_t end, mp_obj_t start) {
  const mp_uint_t diff = ((mp_uint_t)mp_obj_get_int(end) - (mp_uint_t)mp_obj_get_int(start) + TICKS_PERIOD / 2) &
                         (TICKS_PERIOD - 1);
  return MP_OBJ_NEW_SMALL_INT((mp_int_t)diff - (mp_int_t)(TICKS_PERIOD / 2));
}
static MP_DEFINE_CONST_FUN_OBJ_2(time_ticks_diff_obj, time_ticks_diff);

static mp_obj_t time_ticks_add(mp_obj_t ticks, mp_obj_t delta) {
  return MP_OBJ_NEW_SMALL_INT(((mp_uint_t)mp_obj_get_int(ticks) + (mp_uint_t)mp_obj_get_int(delta)) &
                              (TICKS_PERIOD - 1));
}
static MP_DEFINE_CONST_FUN_OBJ_2(time_ticks_add_obj, time_ticks_add);

static mp_obj_t time_monotonic(void) {
  return mp_obj_new_float((mp_float_t)g_host->ticks_ms(g_host->ctx) / 1000);
}
static MP_DEFINE_CONST_FUN_OBJ_0(time_monotonic_obj, time_monotonic);

static mp_obj_t time_time(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return mp_obj_new_float((mp_float_t)tv.tv_sec + (mp_float_t)tv.tv_usec / 1000000);
}
static MP_DEFINE_CONST_FUN_OBJ_0(time_time_obj, time_time);

static mp_obj_t time_time_ns(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return mp_obj_new_int_from_ll((long long)tv.tv_sec * 1000000000LL + (long long)tv.tv_usec * 1000LL);
}
static MP_DEFINE_CONST_FUN_OBJ_0(time_time_ns_obj, time_time_ns);

// localtime([secs]) -> (year, month, mday, hour, minute, second, weekday, yearday)
// with weekday 0 = Monday, as MicroPython.
static mp_obj_t time_localtime(size_t n_args, const mp_obj_t *args) {
  time_t t = n_args > 0 && args[0] != mp_const_none ? (time_t)mp_obj_get_int(args[0]) : time(NULL);
  struct tm tm;
  localtime_r(&t, &tm);
  mp_obj_t items[8] = {
      MP_OBJ_NEW_SMALL_INT(tm.tm_year + 1900), MP_OBJ_NEW_SMALL_INT(tm.tm_mon + 1),
      MP_OBJ_NEW_SMALL_INT(tm.tm_mday),        MP_OBJ_NEW_SMALL_INT(tm.tm_hour),
      MP_OBJ_NEW_SMALL_INT(tm.tm_min),         MP_OBJ_NEW_SMALL_INT(tm.tm_sec),
      MP_OBJ_NEW_SMALL_INT((tm.tm_wday + 6) % 7), MP_OBJ_NEW_SMALL_INT(tm.tm_yday + 1),
  };
  return mp_obj_new_tuple(8, items);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(time_localtime_obj, 0, 1, time_localtime);

// ------------------------------------------------------------------ modules

static void add(mp_obj_t module, const char *name, mp_obj_t value) {
  mp_store_attr(module, qstr_from_str(name), value);
}

static void register_modules(void) {
  mp_obj_t t = mp_obj_new_module(qstr_from_str("tembed"));
  g_tembed = t;
  add(t, "input", MP_OBJ_FROM_PTR(&py_input_obj));
  add(t, "led", MP_OBJ_FROM_PTR(&py_led_obj));
  add(t, "leds", MP_OBJ_FROM_PTR(&py_leds_obj));
  add(t, "leds_off", MP_OBJ_FROM_PTR(&py_leds_off_obj));
  add(t, "led_count", MP_OBJ_FROM_PTR(&py_led_count_obj));
  add(t, "permissions", MP_OBJ_FROM_PTR(&py_permissions_obj));
  add(t, "_read", MP_OBJ_FROM_PTR(&py_read_obj));
  add(t, "_write", MP_OBJ_FROM_PTR(&py_write_obj));
  add(t, "_stat", MP_OBJ_FROM_PTR(&py_stat_obj));
  add(t, "listdir", MP_OBJ_FROM_PTR(&py_listdir_obj));
  add(t, "remove", MP_OBJ_FROM_PTR(&py_remove_obj));
  add(t, "mkdir", MP_OBJ_FROM_PTR(&py_mkdir_obj));

  mp_obj_t tm = mp_obj_new_module(qstr_from_str("time"));
  add(tm, "sleep", MP_OBJ_FROM_PTR(&time_sleep_obj));
  add(tm, "sleep_ms", MP_OBJ_FROM_PTR(&time_sleep_ms_obj));
  add(tm, "sleep_us", MP_OBJ_FROM_PTR(&time_sleep_us_obj));
  add(tm, "ticks_ms", MP_OBJ_FROM_PTR(&time_ticks_ms_obj));
  add(tm, "ticks_diff", MP_OBJ_FROM_PTR(&time_ticks_diff_obj));
  add(tm, "ticks_add", MP_OBJ_FROM_PTR(&time_ticks_add_obj));
  add(tm, "monotonic", MP_OBJ_FROM_PTR(&time_monotonic_obj));
  add(tm, "perf_counter", MP_OBJ_FROM_PTR(&time_monotonic_obj));
  add(tm, "time", MP_OBJ_FROM_PTR(&time_time_obj));
  add(tm, "time_ns", MP_OBJ_FROM_PTR(&time_time_ns_obj));
  add(tm, "localtime", MP_OBJ_FROM_PTR(&time_localtime_obj));

  // json.load()/dump() of the built-in module need a native stream, and
  // open() returns a Python object: a "json" module in sys.modules (found
  // before the built-in one) wraps them; the prelude fills it in.
  add(t, "_json", mp_import_name(qstr_from_str("json"), mp_const_none, MP_OBJ_NEW_SMALL_INT(0)));
  mp_obj_new_module(qstr_from_str("json"));

  mp_obj_t os = mp_obj_new_module(qstr_from_str("os"));
  add(os, "listdir", MP_OBJ_FROM_PTR(&py_listdir_obj));
  add(os, "remove", MP_OBJ_FROM_PTR(&py_remove_obj));
  add(os, "unlink", MP_OBJ_FROM_PTR(&py_remove_obj));
  add(os, "mkdir", MP_OBJ_FROM_PTR(&py_mkdir_obj));
}

// Python half of the board API: open() and os helpers, run inside the
// tembed module so the script's own namespace stays clean.
static const char kPrelude[] =
    "import builtins, os\n"
    "builtins.input = input\n"
    "_files = []\n"
    "class _File:\n"
    "    def __init__(s, path, mode, data, reading):\n"
    "        s.name = path; s.mode = mode; s.closed = False\n"
    "        s._bin = 'b' in mode; s._reading = reading; s._data = data; s._pos = 0; s._size = 0\n"
    "    def _check(s, reading):\n"
    "        if s.closed: raise ValueError('I/O operation on closed file')\n"
    "        if reading != s._reading:\n"
    "            raise OSError('arquivo aberto só para ' + ('leitura' if s._reading else 'gravação'))\n"
    "    def read(s, n=-1):\n"
    "        s._check(True); d = s._data; p = s._pos\n"
    "        e = len(d) if n is None or n < 0 else min(len(d), p + n)\n"
    "        s._pos = e; return d[p:e]\n"
    "    def readline(s, n=-1):\n"
    "        s._check(True); d = s._data; p = s._pos\n"
    "        e = d.find(b'\\n' if s._bin else '\\n', p)\n"
    "        e = len(d) if e < 0 else e + 1\n"
    "        if n is not None and n >= 0: e = min(e, p + n)\n"
    "        s._pos = e; return d[p:e]\n"
    "    def readlines(s):\n"
    "        out = []\n"
    "        while True:\n"
    "            l = s.readline()\n"
    "            if not l: return out\n"
    "            out.append(l)\n"
    "    def __iter__(s): return s\n"
    "    def __next__(s):\n"
    "        l = s.readline()\n"
    "        if not l: raise StopIteration\n"
    "        return l\n"
    "    def seek(s, pos, whence=0):\n"
    "        s._check(True)\n"
    "        s._pos = max(0, min(len(s._data), pos if whence == 0 else s._pos + pos if whence == 1 else len(s._data) + pos))\n"
    "        return s._pos\n"
    "    def tell(s): return s._pos if s._reading else s._size\n"
    "    def write(s, x):\n"
    "        s._check(False)\n"
    "        if s._bin: x = bytes(x)\n"
    "        elif not isinstance(x, str): raise TypeError('write() argument must be str')\n"
    "        s._data.append(x); s._size += len(x)\n"
    "        if s._size - s._pos > 4096: s.flush()\n"
    "        return len(x)\n"
    "    def writelines(s, lines):\n"
    "        for l in lines: s.write(l)\n"
    "    def flush(s):\n"
    "        if s._reading or s.closed or not s._data: return\n"
    "        _write(s.name, (b'' if s._bin else '').join(s._data), True)\n"
    "        s._data = []; s._pos = s._size\n"
    "    def close(s):\n"
    "        if s.closed: return\n"
    "        s.flush(); s.closed = True\n"
    "        if s in _files: _files.remove(s)\n"
    "    def __enter__(s): return s\n"
    "    def __exit__(s, *a): s.close()\n"
    "def _open(path, mode='r', buffering=-1, encoding=None, errors=None, newline=None):\n"
    "    if not isinstance(path, str): raise TypeError('o caminho deve ser str')\n"
    "    m = mode.replace('t', '').replace('b', '')\n"
    "    b = 'b' in mode\n"
    "    if m not in ('r', 'w', 'a', 'x'): raise ValueError('modo não suportado: ' + mode)\n"
    "    if m == 'r': return _File(path, mode, _read(path, b), True)\n"
    "    if m == 'x' and _stat(path) is not None: raise OSError(17, path)\n"
    "    _write(path, b'' if b else '', m == 'a')\n"
    "    f = _File(path, mode, [], False); _files.append(f); return f\n"
    "def _close_all():\n"
    "    for f in list(_files):\n"
    "        try: f.close()\n"
    "        except Exception: pass\n"
    "class _Path:\n"
    "    sep = '/'\n"
    "    @staticmethod\n"
    "    def exists(p): return _stat(p) is not None\n"
    "    @staticmethod\n"
    "    def isdir(p):\n"
    "        st = _stat(p); return st is not None and st[0]\n"
    "    @staticmethod\n"
    "    def isfile(p):\n"
    "        st = _stat(p); return st is not None and not st[0]\n"
    "    @staticmethod\n"
    "    def getsize(p):\n"
    "        st = _stat(p)\n"
    "        if st is None: raise OSError(2, p)\n"
    "        return st[1]\n"
    "    @staticmethod\n"
    "    def join(a, *parts):\n"
    "        for p in parts:\n"
    "            if p.startswith('/'): a = p\n"
    "            elif not a or a.endswith('/'): a = a + p\n"
    "            else: a = a + '/' + p\n"
    "        return a\n"
    "    @staticmethod\n"
    "    def basename(p): return p.rsplit('/', 1)[-1]\n"
    "    @staticmethod\n"
    "    def dirname(p): return p.rsplit('/', 1)[0] if '/' in p else ''\n"
    "    @staticmethod\n"
    "    def splitext(p):\n"
    "        b = p.rsplit('/', 1)[-1]; i = b.rfind('.')\n"
    "        if i <= 0: return (p, '')\n"
    "        return (p[:len(p) - len(b) + i], b[i:])\n"
    "def _os_stat(p):\n"
    "    st = _stat(p)\n"
    "    if st is None: raise OSError(2, p)\n"
    "    return (0x4000 if st[0] else 0x8000, 0, 0, 0, 0, 0, st[1], 0, 0, 0)\n"
    "os.path = _Path\n"
    "os.stat = _os_stat\n"
    "os.getcwd = lambda: '.'\n"
    "os.sep = '/'\n"
    "def _jfmt(o, ind, sk, lvl):\n"
    "    if isinstance(o, (dict, list, tuple)) and o:\n"
    "        d = isinstance(o, dict)\n"
    "        items = (sorted(o) if sk else list(o)) if d else o\n"
    "        if ind is None: pad, end, sep = '', '', ', '\n"
    "        else: pad, end, sep = '\\n' + ' ' * (ind * (lvl + 1)), '\\n' + ' ' * (ind * lvl), ','\n"
    "        f = (lambda k: pad + _json.dumps(str(k)) + ': ' + _jfmt(o[k], ind, sk, lvl + 1)) if d else (lambda v: pad + _jfmt(v, ind, sk, lvl + 1))\n"
    "        return ('{' if d else '[') + sep.join(f(x) for x in items) + end + ('}' if d else ']')\n"
    "    return _json.dumps(o)\n"
    "def _jdumps(o, indent=None, sort_keys=False, separators=None, ensure_ascii=True):\n"
    "    if indent is None and not sort_keys:\n"
    "        return _json.dumps(o) if separators is None else _json.dumps(o, separators=separators)\n"
    "    return _jfmt(o, indent, sort_keys, 0)\n"
    "def _jload(f):\n"
    "    return _json.loads(f.read()) if isinstance(f, _File) else _json.load(f)\n"
    "def _jdump(o, f, **k):\n"
    "    if isinstance(f, _File) or k: f.write(_jdumps(o, **k))\n"
    "    else: _json.dump(o, f)\n"
    "import json\n"
    "json.loads = _json.loads\n"
    "json.dumps = _jdumps\n"
    "json.load = _jload\n"
    "json.dump = _jdump\n";

static void run_prelude(void) {
  mp_obj_t args[2] = {
      mp_obj_new_str(kPrelude, sizeof(kPrelude) - 1),
      MP_OBJ_FROM_PTR(mp_obj_module_get_globals(g_tembed)),
  };
  mp_call_function_n_kw(MP_OBJ_FROM_PTR(&mp_builtin_exec_obj), 2, 0, args);
}

static void close_files(void) {
  nlr_buf_t nlr;
  if (nlr_push(&nlr) == 0) {
    mp_call_function_0(mp_load_attr(g_tembed, qstr_from_str("_close_all")));
    nlr_pop();
  }
}

// ------------------------------------------------------------------ run

static void copy_text(char *out, size_t cap, const char *text, size_t len) {
  if (len >= cap) {
    len = cap - 1;
    // Do not cut a UTF-8 sequence in half.
    while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) --len;
  }
  memcpy(out, text, len);
  out[len] = '\0';
  // One line only.
  char *nl = strchr(out, '\n');
  if (nl != NULL) *nl = '\0';
}

static void describe(mp_obj_t exc, qstr main_name, script_result_t *result) {
  vstr_t vstr;
  mp_print_t print;
  vstr_init_print(&vstr, 64, &print);
  mp_obj_print_helper(&print, exc, PRINT_EXC);
  copy_text(result->error, sizeof(result->error), vstr.buf, vstr.len);
  vstr_clear(&vstr);

  // Traceback entries go from the innermost frame outwards: the first one in
  // the main script is the line to show.
  size_t n = 0;
  size_t *values = NULL;
  mp_obj_exception_get_traceback(exc, &n, &values);
  for (size_t i = 0; i + 2 < n; i += 3) {
    if (values[i] == main_name) {
      result->error_line = (int)values[i + 1];
      break;
    }
  }
}

static void handle_exception(mp_obj_t exc, qstr main_name, script_result_t *result) {
  const mp_obj_type_t *type = mp_obj_get_type(exc);
  if (mp_obj_is_subclass_fast(MP_OBJ_FROM_PTR(type), MP_OBJ_FROM_PTR(&mp_type_SystemExit))) {
    mp_obj_t code = mp_obj_exception_get_value(exc);
    if (code == mp_const_none || (mp_obj_is_small_int(code) && MP_OBJ_SMALL_INT_VALUE(code) == 0)) {
      result->status = SCRIPT_OK;
      return;
    }
    result->status = SCRIPT_ERROR;
    if (mp_obj_is_str(code)) {
      size_t len;
      const char *text = mp_obj_str_get_data(code, &len);
      err_strn(NULL, text, len);
      err_strn(NULL, "\n", 1);
      copy_text(result->error, sizeof(result->error), text, len);
    } else {
      snprintf(result->error, sizeof(result->error), "sys.exit(%d)", (int)mp_obj_get_int(code));
    }
    return;
  }
  result->status = SCRIPT_ERROR;
  mp_obj_print_exception(&err_print, exc);
  describe(exc, main_name, result);
}

void script_python_run(const script_run_t *run, script_result_t *result) {
  memset(result, 0, sizeof(*result));
  const script_host_t *host = run->host;
  void *heap = host->alloc(host->ctx, run->heap_bytes);
  if (heap == NULL) {
    result->status = SCRIPT_NO_MEMORY;
    snprintf(result->error, sizeof(result->error), "sem memória para o interpretador (%u KB)",
             (unsigned)(run->heap_bytes / 1024));
    return;
  }

  g_host = host;
  g_stop = SCRIPT_RUN;
  g_heap_peak = 0;
  g_tembed = MP_OBJ_NULL;

  volatile int stack_top = 0;
  mp_stack_set_top((void *)&stack_top);
  mp_stack_set_limit(run->stack_bytes);
  gc_init(heap, (uint8_t *)heap + run->heap_bytes);
  mp_init();

  // Set after nlr_push() and read after a raise lands back here (longjmp with
  // MICROPY_NLR_SETJMP): it must be volatile or it may come back as its value
  // at the time of the push.
  volatile qstr main_name = MP_QSTRnull;
  nlr_buf_t nlr;
  nlr.ret_val = NULL;
  if (nlr_push(&nlr) == 0) {
    nlr_set_abort(&nlr);
    main_name = qstr_from_str(run->name != NULL ? run->name : "script.py");
    mp_obj_list_append(mp_sys_argv, MP_OBJ_NEW_QSTR(main_name));
    register_modules();
    run_prelude();

    mp_store_global(MP_QSTR___file__, MP_OBJ_NEW_QSTR(main_name));
    mp_lexer_t *lex = mp_lexer_new_from_str_len(main_name, run->source, run->length, 0);
    mp_parse_tree_t tree = mp_parse(lex, MP_PARSE_FILE_INPUT);
    mp_obj_t module_fun = mp_compile(&tree, main_name, false);
    mp_call_function_0(module_fun);
    nlr_pop();
    result->status = SCRIPT_OK;
  } else if (nlr.ret_val == NULL) {
    // VM abort: stop button or time limit.
    result->status = g_stop == SCRIPT_TIME_UP ? SCRIPT_TIMEOUT : SCRIPT_STOPPED;
  } else {
    handle_exception(MP_OBJ_FROM_PTR(nlr.ret_val), main_name, result);
  }
  nlr_set_abort(NULL);

  // Flush files left open (not after a stop: the user asked to halt now).
  if (g_tembed != MP_OBJ_NULL && result->status != SCRIPT_STOPPED && result->status != SCRIPT_TIMEOUT) {
    const int saved = g_stop;
    close_files();
    g_stop = saved;
  }

  note_heap();
  result->heap_peak = g_heap_peak;
  mp_deinit();
  host->free(host->ctx, heap);
  g_tembed = MP_OBJ_NULL;
  g_host = NULL;
}

const char *script_python_version(void) {
  return "MicroPython " MICROPY_VERSION_STRING;
}
