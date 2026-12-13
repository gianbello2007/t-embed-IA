// T-Embed AI: MicroPython configuration for the script runner.
//
// The interpreter is the official MicroPython core (embed port), built as a
// library.  One script runs at a time, in its own FreeRTOS task, with a fresh
// interpreter and a GC heap taken from PSRAM for that run only.  The board
// features a script may use come from the `tembed` module and from `open()`,
// both provided by src/script/PythonEngine.c through the permission layer.
//
// After changing this file run tools/runtimes/fetch.sh: the generated
// headers in genhdr/ depend on these options.

#include <port/mpconfigport_common.h>
#include <limits.h>
#include <sys/types.h>  // ssize_t and off_t for py/stream.h, as the esp32 port

// newlib (ESP-IDF) has no SSIZE_MAX; ssize_t is 32 bits there (as the
// official esp32 port sets it).
#ifndef SSIZE_MAX
#define MP_SSIZE_MAX (0x7fffffff)
#endif

#define MICROPY_CONFIG_ROM_LEVEL (MICROPY_CONFIG_ROM_LEVEL_EXTRA_FEATURES)

// Core.
#define MICROPY_ENABLE_COMPILER (1)
#define MICROPY_ENABLE_GC (1)
#define MICROPY_PY_GC (1)
#define MICROPY_NLR_SETJMP (1)  // as the official esp32 port
#if defined(__XTENSA__)
#define MICROPY_GCREGS_SETJMP (1)  // gc_collect() spills register windows itself
#endif
#define MICROPY_STACK_CHECK (1)
#define MICROPY_ENABLE_SOURCE_LINE (1)
#define MICROPY_ERROR_REPORTING (MICROPY_ERROR_REPORTING_DETAILED)
#define MICROPY_LONGINT_IMPL (MICROPY_LONGINT_IMPL_MPZ)
#define MICROPY_FLOAT_IMPL (MICROPY_FLOAT_IMPL_DOUBLE)
#define MICROPY_KBD_EXCEPTION (0)
#define MICROPY_ENABLE_SCHEDULER (1)
// The stop button and the time limit abort the VM (not catchable by the
// script): tembed_py_poll() runs every MICROPY_VM_HOOK_COUNT branches.
#define MICROPY_ENABLE_VM_ABORT (1)
#define MICROPY_VM_HOOK_COUNT (64)
#define MICROPY_VM_HOOK_INIT static unsigned int vm_hook_divisor = MICROPY_VM_HOOK_COUNT;
#define MICROPY_VM_HOOK_POLL \
  if (--vm_hook_divisor == 0) {        \
    vm_hook_divisor = MICROPY_VM_HOOK_COUNT; \
    tembed_py_poll();                  \
  }
#define MICROPY_VM_HOOK_LOOP MICROPY_VM_HOOK_POLL
#define MICROPY_VM_HOOK_RETURN MICROPY_VM_HOOK_POLL
#define MICROPY_HELPER_REPL (0)
#define MICROPY_ENABLE_EXTERNAL_IMPORT (1)  // import other .py files of the script folder
#define MICROPY_READER_VFS (0)
#define MICROPY_CAN_OVERRIDE_BUILTINS (1)
#define MICROPY_PY___FILE__ (1)
#define MICROPY_ALLOC_PATH_MAX (256)
#define MICROPY_USE_INTERNAL_PRINTF (0)
#define MICROPY_ENABLE_FINALISER (0)
#define MICROPY_PY_THREAD (0)
#define MICROPY_MODULE_FROZEN (0)
#define MICROPY_PERSISTENT_CODE_LOAD (0)
#define MICROPY_EMIT_XTENSA (0)
#define MICROPY_EMIT_XTENSAWIN (0)

// Built-in functions and types.
#define MICROPY_PY_BUILTINS_INPUT (0)  // input() comes from PythonEngine.c (on-screen keyboard)
#define MICROPY_PY_BUILTINS_HELP (0)
#define MICROPY_PY_BUILTINS_STR_UNICODE (1)

// Modules compiled in (core and the extmod files copied by fetch.sh).
#define MICROPY_PY_SYS (1)
#define MICROPY_PY_SYS_EXIT (1)
#define MICROPY_PY_SYS_PATH (1)
#define MICROPY_PY_SYS_STDFILES (0)
#define MICROPY_PY_SYS_PLATFORM "t-embed-ai"
#define MICROPY_PY_IO (1)
#define MICROPY_PY_MATH (1)
#define MICROPY_PY_CMATH (1)
#define MICROPY_PY_STRUCT (1)
#define MICROPY_PY_ARRAY (1)
#define MICROPY_PY_COLLECTIONS (1)
#define MICROPY_PY_JSON (1)
#define MICROPY_PY_RANDOM (1)
#define MICROPY_PY_RANDOM_EXTRA_FUNCS (1)
#define MICROPY_PY_RANDOM_SEED_INIT_FUNC (tembed_py_random_seed())
#define MICROPY_PY_RE (1)
#define MICROPY_PY_HEAPQ (1)
#define MICROPY_PY_BINASCII (1)
#define MICROPY_PY_BINASCII_CRC32 (0)

// Not compiled in: provided by PythonEngine.c (time, tembed) or not offered
// to scripts at all (no network, machine, os, file system mount).
#define MICROPY_PY_TIME (0)
#define MICROPY_PY_OS (0)
#define MICROPY_PY_ASYNCIO (0)
#define MICROPY_PY_SELECT (0)
#define MICROPY_PY_MACHINE (0)
#define MICROPY_PY_NETWORK (0)
#define MICROPY_PY_SOCKET (0)
#define MICROPY_PY_SSL (0)
#define MICROPY_PY_HASHLIB (0)
#define MICROPY_PY_CRYPTOLIB (0)
#define MICROPY_PY_DEFLATE (0)
#define MICROPY_PY_FRAMEBUF (0)
#define MICROPY_PY_UCTYPES (0)
#define MICROPY_PY_BTREE (0)
#define MICROPY_PY_PLATFORM (0)
#define MICROPY_PY_VFS (0)
#define MICROPY_VFS (0)
#define MICROPY_PY_WEBSOCKET (0)
#define MICROPY_PY_WEBREPL (0)
#define MICROPY_PY_ONEWIRE (0)
#define MICROPY_PY_BLUETOOTH (0)
#define MICROPY_PY_LWIP (0)
#define MICROPY_PY_OPENAMP (0)
#define MICROPY_PY_MARSHAL (0)

#ifndef __ASSEMBLER__
uint32_t tembed_py_random_seed(void);
void tembed_py_poll(void);
#endif
