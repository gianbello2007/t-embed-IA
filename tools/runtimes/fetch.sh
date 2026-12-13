#!/usr/bin/env bash
# Fetches the two script interpreters at pinned, verified commits and puts
# their sources where PlatformIO builds them:
#
#   lib/micropython  MicroPython v1.29.0, embed port.  The QSTR and module
#                    tables are generated here for lib/micropython/mpconfigport.h
#                    (needs make, a C preprocessor and Python 3).
#   lib/quickjs      QuickJS-ng v0.18.0 (interpreter sources only).
#
# The CI runs this before every build.  Run it once before building on your
# computer (Linux, macOS or WSL).  Nothing is executed on the board: these are
# C sources compiled into the firmware.
set -euo pipefail

MP_VERSION=v1.29.0
MP_COMMIT=0fd6c573ea815774668bbb16b8e197c8822368b2
MP_URL=https://github.com/micropython/micropython
QJS_VERSION=v0.18.0
QJS_COMMIT=d7215b0ad3fc2c562e8317fd9bca058fd4863804
QJS_URL=https://github.com/quickjs-ng/quickjs

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
MP_LIB="$ROOT/lib/micropython"
QJS_LIB="$ROOT/lib/quickjs"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

checkout() {  # url version commit dir
  git -c advice.detachedHead=false clone --quiet --depth 1 --branch "$2" "$1" "$4"
  local got
  got=$(git -C "$4" rev-parse HEAD)
  if [ "$got" != "$3" ]; then
    echo "$1 $2: expected commit $3, got $got" >&2
    exit 1
  fi
}

# Generated output depends on the configuration: rebuild when it changes.
mp_stamp="$MP_VERSION $MP_COMMIT $(sha256sum "$MP_LIB/mpconfigport.h" "$ROOT/tools/runtimes/micropython_embed.mk" | sha256sum | cut -c1-16)"
if [ "$(cat "$MP_LIB/VERSION" 2>/dev/null)" = "$mp_stamp" ] && [ -d "$MP_LIB/py" ]; then
  echo "MicroPython $MP_VERSION already in lib/micropython"
else
  echo "MicroPython $MP_VERSION: fetching and generating"
  checkout "$MP_URL" "$MP_VERSION" "$MP_COMMIT" "$WORK/micropython"
  mkdir "$WORK/gen"
  cp "$MP_LIB/mpconfigport.h" "$WORK/gen/"
  make -s -C "$WORK/gen" -f "$ROOT/tools/runtimes/micropython_embed.mk" \
    MICROPYTHON_TOP="$WORK/micropython" >/dev/null
  PKG="$WORK/gen/micropython_embed"
  MP="$WORK/micropython"
  rm -rf "$MP_LIB/py" "$MP_LIB/genhdr" "$MP_LIB/shared" "$MP_LIB/port" "$MP_LIB/extmod" "$MP_LIB/lib"
  mkdir -p "$MP_LIB/port" "$MP_LIB/extmod" "$MP_LIB/lib/re1.5"
  cp -r "$PKG/py" "$PKG/genhdr" "$PKG/shared" "$MP_LIB/"
  # The embed port's embed_util.c and mphalport.c are not used:
  # src/script/PythonEngine.c implements those hooks for the board.
  cp "$PKG/port/mphalport.h" "$PKG/port/mpconfigport_common.h" "$MP_LIB/port/"
  cp "$MP/extmod/modplatform.h" "$MP/extmod/modbinascii.c" "$MP/extmod/modheapq.c" \
     "$MP/extmod/modjson.c" "$MP/extmod/modrandom.c" "$MP/extmod/modre.c" "$MP_LIB/extmod/"
  cp "$MP/lib/re1.5/"*.c "$MP/lib/re1.5/"*.h "$MP_LIB/lib/re1.5/"
  cp "$MP/LICENSE" "$MP_LIB/LICENSE"
  echo "$mp_stamp" > "$MP_LIB/VERSION"
fi

qjs_stamp="$QJS_VERSION $QJS_COMMIT"
if [ "$(cat "$QJS_LIB/VERSION" 2>/dev/null)" = "$qjs_stamp" ] && [ -f "$QJS_LIB/quickjs.c" ]; then
  echo "QuickJS-ng $QJS_VERSION already in lib/quickjs"
else
  echo "QuickJS-ng $QJS_VERSION: fetching"
  checkout "$QJS_URL" "$QJS_VERSION" "$QJS_COMMIT" "$WORK/quickjs"
  Q="$WORK/quickjs"
  find "$QJS_LIB" -maxdepth 1 -type f ! -name library.json -delete
  cp "$Q"/quickjs.c "$Q"/quickjs.h "$Q"/quickjs-atom.h "$Q"/quickjs-opcode.h "$Q"/quickjs-c-atomics.h \
     "$Q"/libregexp.c "$Q"/libregexp.h "$Q"/libregexp-opcode.h "$Q"/libunicode.c "$Q"/libunicode.h \
     "$Q"/libunicode-table.h "$Q"/dtoa.c "$Q"/dtoa.h "$Q"/cutils.h "$Q"/list.h "$Q"/builtin-*.h \
     "$Q"/LICENSE "$QJS_LIB/"
  echo "$qjs_stamp" > "$QJS_LIB/VERSION"
fi
