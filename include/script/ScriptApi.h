#pragma once

// Interface between the script engines (MicroPython and QuickJS, written in
// C) and the firmware.  An engine runs one script and reaches the board only
// through script_host_t, whose functions apply the permissions the user
// granted on the confirmation screen.  The same engines run on the computer
// in tests/host with a test host.

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  SCRIPT_OK = 0,         // ran to the end (or sys.exit / process ended)
  SCRIPT_ERROR = 1,      // syntax error or uncaught exception
  SCRIPT_STOPPED = 2,    // the user stopped it
  SCRIPT_TIMEOUT = 3,    // the time limit passed
  SCRIPT_NO_MEMORY = 4,  // the interpreter could not be started (no PSRAM)
} script_status_t;

// Output streams.
enum { SCRIPT_OUT = 0, SCRIPT_ERR = 1 };

// script_host_t.poll() results.
enum { SCRIPT_RUN = 0, SCRIPT_STOP = 1, SCRIPT_TIME_UP = 2 };

// File results (negative) and permission bits.
enum {
  SCRIPT_FS_OK = 0,
  SCRIPT_FS_DENIED = -1,     // outside the script folder or permission not granted
  SCRIPT_FS_NOT_FOUND = -2,
  SCRIPT_FS_IO = -3,         // MicroSD error or card missing
  SCRIPT_FS_TOO_BIG = -4,    // larger than the buffer / the per-file limit
  SCRIPT_FS_INVALID = -5,    // bad name
  SCRIPT_FS_IS_DIR = -6,
};
enum { SCRIPT_PERM_READ = 1, SCRIPT_PERM_WRITE = 2, SCRIPT_PERM_LEDS = 4 };

typedef void (*script_list_fn)(void *user, const char *name, int is_dir, uint32_t size);

typedef struct script_host {
  void *ctx;

  // Interpreter memory (PSRAM on the board).
  void *(*alloc)(void *ctx, size_t size);
  void *(*realloc)(void *ctx, void *ptr, size_t size);
  void (*free)(void *ctx, void *ptr);

  // Console.
  void (*write)(void *ctx, int stream, const char *data, size_t len);
  // Shows `prompt` with the on-screen keyboard and waits.  Copies the answer
  // into `out` (NUL-terminated, truncated to cap - 1) and returns its length,
  // or -1 when the run is being stopped.
  int (*read_line)(void *ctx, const char *prompt, char *out, size_t cap);

  // Called often by the interpreters: SCRIPT_RUN, SCRIPT_STOP or
  // SCRIPT_TIME_UP.  Also lets the other tasks run.
  int (*poll)(void *ctx);
  // Waits, returning early when the run is being stopped.
  void (*sleep_ms)(void *ctx, uint32_t ms);
  uint32_t (*ticks_ms)(void *ctx);
  uint32_t (*random)(void *ctx);
  int (*permissions)(void *ctx);  // SCRIPT_PERM_* bits

  // Files.  Paths are as the script wrote them: relative ones start at the
  // script folder.  Everything outside that folder is SCRIPT_FS_DENIED.
  int (*file_stat)(void *ctx, const char *path, int *is_dir, uint32_t *size);
  // Reads the whole file into buf (at most cap bytes; SCRIPT_FS_TOO_BIG
  // when it does not fit).
  int (*file_read)(void *ctx, const char *path, char *buf, size_t cap, size_t *len);
  int (*file_write)(void *ctx, const char *path, const char *data, size_t len, int append);
  int (*file_remove)(void *ctx, const char *path);
  int (*file_mkdir)(void *ctx, const char *path);
  int (*file_list)(void *ctx, const char *path, script_list_fn emit, void *user);
  // Python imports: stat/read a module file of the script folder.  Allowed
  // even without the file permission (it is code the user chose to run).
  int (*import_stat)(void *ctx, const char *path, int *is_dir);
  int (*import_read)(void *ctx, const char *path, char *buf, size_t cap, size_t *len);

  // RGB LEDs (only with SCRIPT_PERM_LEDS; SCRIPT_FS_DENIED otherwise).
  int (*led_count)(void *ctx);
  int (*led_set)(void *ctx, int index, uint8_t r, uint8_t g, uint8_t b);  // index -1: all
} script_host_t;

typedef struct {
  const char *source;  // UTF-8 text, need not be NUL-terminated
  size_t length;
  const char *name;    // file name used in error messages ("main.py")
  size_t heap_bytes;   // Python GC heap / JavaScript memory limit
  size_t stack_bytes;  // C stack the interpreter may use (below the task's size)
  const script_host_t *host;
} script_run_t;

typedef struct {
  script_status_t status;
  int error_line;     // line of the error in the main script, 0 when unknown
  char error[160];    // one-line summary, e.g. "NameError: name 'x' isn't defined"
  size_t heap_peak;   // most interpreter memory seen in use, in bytes
} script_result_t;

// Run one script to the end on the calling task.  The engine keeps no state
// between runs.
void script_python_run(const script_run_t *run, script_result_t *result);
void script_js_run(const script_run_t *run, script_result_t *result);

// Engine versions for the about screens ("MicroPython 1.29.0").
const char *script_python_version(void);
const char *script_js_version(void);

#ifdef __cplusplus
}
#endif
