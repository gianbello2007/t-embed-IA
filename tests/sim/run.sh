#!/usr/bin/env bash
# Interface simulator: compiles the real screens for the computer, walks
# through them and writes PNG pictures (3x) to the output folder.
#   bash tests/sim/run.sh [output folder]
set -euo pipefail
cd "$(dirname "$0")/../.."
BUILD="${TMPDIR:-/tmp}/t-embed-sim"
OUT="${1:-$BUILD/telas}"
mkdir -p "$BUILD/obj" "$OUT"
rm -rf "$BUILD/card" "$BUILD/raw"
mkdir -p "$BUILD/raw"
cp -r tests/sim/card "$BUILD/card"
FLAGS="-std=gnu++11 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra -Wno-format \
-Wno-sign-compare -fno-access-control -DT_EMBED_AI_VERSION=\\\"simulador\\\" \
-Itests/sim/stubs -Itests/sim -Iinclude"
SOURCES="src/ui/*.cpp src/apps/*.cpp src/apps/lab/*.cpp src/editor/*.cpp src/text/*.cpp src/terminal/*.cpp src/lab/*.cpp
         src/core/AppManager.cpp src/core/PowerPolicy.cpp src/core/HealthPolicy.cpp src/services/FileOps.cpp
         src/services/Settings.cpp src/services/Paths.cpp src/services/TimeService.cpp src/ai/AiConfig.cpp
         src/ai/CodeBlocks.cpp src/usb/KeyLayout.cpp src/usb/TransferProtocol.cpp src/usb/VoiceLink.cpp src/voice/*.cpp src/agent/*.cpp src/phone/Session.cpp src/phone/ScreenCodec.cpp
         src/phone/PhoneService.cpp src/phone/WifiLink.cpp src/services/ReminderService.cpp
         src/script/ScriptSandbox.cpp src/net/BodySink.cpp
         tests/sim/fakes.cpp tests/sim/main.cpp"
# Objects are kept between runs; a changed header rebuilds everything.
NEWEST=$(find include tests/sim/stubs tests/sim/sim.h -type f -printf '%T@\n' | sort -n | tail -1)
if [ "$(cat "$BUILD/headers" 2>/dev/null)" != "$NEWEST" ]; then rm -f "$BUILD"/obj/*.o; fi
echo "$NEWEST" > "$BUILD/headers"
for source in $SOURCES; do
  object="$BUILD/obj/$(echo "$source" | tr / _).o"
  if [ "$source" -nt "$object" ]; then echo "$source $object"; fi
done | xargs -r -P "$(nproc)" -L1 sh -c "g++ $FLAGS -c \$0 -o \$1"
# The word list, under the names the firmware's build gives it.
printf '.section .rodata\n.global _binary_data_words_pt_bin_start\n.global _binary_data_words_pt_bin_end\n_binary_data_words_pt_bin_start:\n.incbin "data/words/pt.bin"\n_binary_data_words_pt_bin_end:\n.section .note.GNU-stack,"",@progbits\n' > "$BUILD/words.s"
gcc -c "$BUILD/words.s" -o "$BUILD/obj/words.o"
g++ -fsanitize=address,undefined -Wl,--wrap=time "$BUILD"/obj/*.o -lmbedcrypto -o "$BUILD/sim"
# Only the program, for the tests of the phone app (tests/phone).
if [ "${SIM_BUILD_ONLY:-0}" = "1" ]; then echo "$BUILD/sim"; exit 0; fi
# Characters used in the texts of the screens (not in comments).
python3 - > "$BUILD/caracteres.txt" <<'PY'
import glob, re
found = set()
for path in glob.glob("src/apps/**/*.cpp", recursive=True) + glob.glob("src/ui/*.cpp") + glob.glob("include/apps/*.h"):
    code = re.sub(r"//.*", "", open(path, encoding="utf-8").read())
    for text in re.findall(r'"((?:[^"\\\n]|\\.)*)"', code):
        found.update(c for c in text if ord(c) > 126)
print("".join(sorted(found)), end="")
PY
"$BUILD/sim" "$BUILD/raw" "$BUILD/card" "$BUILD/caracteres.txt"
python3 tests/sim/pictures.py "$BUILD/raw" "$OUT"
echo "Telas em $OUT"
