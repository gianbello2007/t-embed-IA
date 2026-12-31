#!/usr/bin/env bash
# Builds and runs the host-side unit tests (pure logic, no hardware) with
# AddressSanitizer and UndefinedBehaviorSanitizer.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${TMPDIR:-/tmp}/t-embed-host-tests"
mkdir -p "$OUT"
FLAGS=(-std=gnu++17 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra
       -Itests/host/stubs -Iinclude)

# The firmware is built as C++11 (Arduino-ESP32 2.x): the logic shared with
# the board must also compile under that standard, not only under the
# tests' C++17.
for src in src/core/HealthPolicy.cpp src/core/PowerPolicy.cpp src/core/DiagReport.cpp src/lab/*.cpp \
           src/editor/*.cpp src/text/*.cpp src/terminal/CommandLine.cpp src/usb/KeyLayout.cpp src/usb/TransferProtocol.cpp src/usb/VoiceLink.cpp \
           src/voice/*.cpp src/agent/JsonArgs.cpp src/agent/LedShow.cpp src/agent/Melody.cpp src/agent/Notebook.cpp src/agent/ReminderBook.cpp \
           src/agent/ToolSpecs.cpp src/ai/CodeBlocks.cpp src/ui/RichText.cpp; do
  g++ -std=gnu++11 -fsyntax-only -Wall -Wextra -Werror -Itests/host/stubs -Iinclude "$src"
done
for src in src/phone/Session.cpp src/phone/ScreenCodec.cpp src/phone/PhoneService.cpp src/phone/WifiLink.cpp src/apps/PhoneApp.cpp; do
  g++ -std=gnu++11 -fsyntax-only -Wall -Wextra -Wno-format -Wno-sign-compare -DT_EMBED_AI_VERSION=\"teste\" -Itests/sim/stubs -Iinclude "$src"
done
for header in hardware/EncoderLogic.h services/WiFiLogic.h net/TlsError.h; do
  echo "#include \"$header\"" | g++ -std=gnu++11 -fsyntax-only -Wall -Wextra -Werror -Iinclude -x c++ -
done
echo "C++11 check OK"

g++ "${FLAGS[@]}" tests/host/test_editor.cpp src/editor/TextBuffer.cpp src/editor/Syntax.cpp \
    src/editor/LineDiff.cpp -o "$OUT/test_editor"
"$OUT/test_editor"

# Encoder: detents, chatter and bounce of a worn knob, sensitivities.
g++ "${FLAGS[@]}" tests/host/test_input.cpp -o "$OUT/test_input"
"$OUT/test_input"

# Smart keyboard: prediction with the real word list, what each key does and
# how much turning a sentence takes.
g++ "${FLAGS[@]}" tests/host/test_keyboard.cpp src/text/*.cpp -o "$OUT/test_keyboard"
"$OUT/test_keyboard"

# Wi-Fi: connection attempts judged by the driver's events, reasons.
g++ "${FLAGS[@]}" tests/host/test_wifi.cpp -o "$OUT/test_wifi"
"$OUT/test_wifi"

# HTTPS roots: the core's bundle lookup finds the roots the APIs chain to.
g++ "${FLAGS[@]}" tests/host/test_ca_bundle.cpp -o "$OUT/test_ca_bundle"
"$OUT/test_ca_bundle"

g++ "${FLAGS[@]}" tests/host/test_richtext.cpp src/ui/RichText.cpp tests/host/stubs/utf8.cpp \
    -o "$OUT/test_richtext"
"$OUT/test_richtext"

g++ "${FLAGS[@]}" tests/host/test_terminal.cpp src/ai/CodeBlocks.cpp src/terminal/CommandLine.cpp \
    -o "$OUT/test_terminal"
"$OUT/test_terminal"

g++ "${FLAGS[@]}" tests/host/test_usb.cpp src/usb/KeyLayout.cpp src/usb/TransferProtocol.cpp \
    -o "$OUT/test_usb"
"$OUT/test_usb"

# End to end: the board's transfer code (simulated over a pipe, with faults)
# against the real Python receiver.
g++ "${FLAGS[@]}" tests/host/cdc_sim.cpp src/usb/TransferProtocol.cpp src/usb/VoiceLink.cpp \
    -o "$OUT/cdc_sim"
python3 tests/host/test_transfer.py "$OUT/cdc_sim"
# The same for voice commands, against the real PC assistant (pc/tembed_pc)
# with a fake speech recogniser and a fake computer.
python3 tests/pc/test_voice.py "$OUT/cdc_sim"
# And for what the AI of the board asks of the computer.
python3 tests/pc/test_task.py "$OUT/cdc_sim"

# Spoken conversation: queues, base64, streaming JSON, WebSocket frames and a
# whole session; then the same code over a socket against a real WebSocket
# library (with ThreadSanitizer: network and interface are two tasks).
g++ "${FLAGS[@]}" tests/host/test_voice_live.cpp src/voice/*.cpp -o "$OUT/test_voice_live"
"$OUT/test_voice_live"
if python3 -c "import websockets" 2>/dev/null; then
  g++ -std=gnu++17 -g -O1 -fsanitize=thread -Wall -Wextra -Itests/host/stubs -Iinclude tests/host/live_client.cpp \
      src/voice/*.cpp -lpthread -o "$OUT/live_client"
  python3 tests/host/test_live.py "$OUT/live_client"
elif [ "${REQUIRE_RUNTIMES:-0}" = "1" ]; then
  echo "python package websockets missing" >&2
  exit 1
else
  echo "live conversation over a socket skipped (pip install websockets)"
fi

# AI agent: tool arguments and declarations, melodies, lights, reminders.
g++ "${FLAGS[@]}" tests/host/test_agent.cpp src/agent/JsonArgs.cpp src/agent/LedShow.cpp src/agent/Melody.cpp src/agent/Notebook.cpp \
    src/agent/ReminderBook.cpp src/agent/ToolSpecs.cpp src/voice/Codec.cpp src/lab/AudioTools.cpp -o "$OUT/test_agent"
"$OUT/test_agent"
python3 tests/host/test_agent.py "$OUT/test_agent"

# The phone app's side of the board: screen compression and a session over a
# fake connection (files, uploads that go on, damaged requests).
g++ -std=gnu++17 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra -Wno-sign-compare \
    -Wno-format-truncation -Itests/sim/stubs -Iinclude -DT_EMBED_AI_VERSION=\"teste\" tests/host/test_phone.cpp src/phone/Session.cpp \
    src/phone/ScreenCodec.cpp src/services/FileOps.cpp src/services/Paths.cpp src/usb/TransferProtocol.cpp -o "$OUT/test_phone"
"$OUT/test_phone"

# Hardware Lab logic: IR frames, PN532 frames, radio math, charger and gauge
# decoding, test tones, level meter, MicroSD pattern.
g++ "${FLAGS[@]}" tests/host/test_lab.cpp src/lab/IrCodec.cpp src/lab/Pn532Protocol.cpp src/lab/RadioMath.cpp \
    src/lab/AudioTools.cpp src/lab/PowerStatus.cpp src/lab/SdPattern.cpp -o "$OUT/test_lab"
"$OUT/test_lab"

# Stability and power policy (boot record, safe mode, memory levels, screen
# stages) and the diagnostic report.
g++ "${FLAGS[@]}" tests/host/test_health.cpp src/core/HealthPolicy.cpp src/core/PowerPolicy.cpp \
    src/core/DiagReport.cpp -o "$OUT/test_health"
"$OUT/test_health"

# Script runner: the file sandbox (always) and the real MicroPython and
# QuickJS engines (when tools/runtimes/fetch.sh has put them in lib/; CI sets
# REQUIRE_RUNTIMES=1 so they can never be skipped there).
g++ "${FLAGS[@]}" tests/host/test_script_sandbox.cpp src/script/ScriptSandbox.cpp src/services/Paths.cpp \
    -o "$OUT/test_script_sandbox"
"$OUT/test_script_sandbox"

if [ -f lib/micropython/py/runtime.c ] && [ -f lib/quickjs/quickjs.c ]; then
  # Third-party engines: built once per run without sanitizers (MicroPython's
  # garbage collector scans the C stack, which AddressSanitizer would flag),
  # with the same configuration as the firmware.  QuickJS keeps its asserts
  # here (no NDEBUG) so a leaked object fails the test.
  ENGINE="$OUT/engines"
  rm -rf "$ENGINE" && mkdir -p "$ENGINE"
  MP_SRC=(lib/micropython/py/*.c lib/micropython/extmod/*.c lib/micropython/shared/runtime/gchelper_generic.c)
  for src in "${MP_SRC[@]}"; do
    gcc -std=gnu99 -O1 -g -w -Ilib/micropython -Iinclude -c "$src" \
        -o "$ENGINE/mp_$(echo "$src" | tr '/.' '__').o"
  done
  for src in quickjs libregexp libunicode dtoa; do
    gcc -std=gnu11 -O1 -g -w -D__STDC_NO_ATOMICS__=1 -Ilib/quickjs -c "lib/quickjs/$src.c" -o "$ENGINE/qjs_$src.o"
  done
  gcc -std=gnu99 -O1 -g -Wall -Wextra -Wno-unused-parameter -Ilib/micropython -Iinclude \
      -c src/script/PythonEngine.c -o "$ENGINE/PythonEngine.o"
  gcc -std=gnu11 -O1 -g -Wall -Wextra -Wno-unused-parameter -D__STDC_NO_ATOMICS__=1 -Ilib/quickjs -Iinclude \
      -c src/script/JsEngine.c -o "$ENGINE/JsEngine.o"
  g++ -std=gnu++17 -O1 -g -Wall -Wextra -Itests/host/stubs -Iinclude tests/host/test_scripts.cpp \
      src/script/ScriptSandbox.cpp src/services/Paths.cpp "$ENGINE"/*.o -lm -lpthread -o "$OUT/test_scripts"
  "$OUT/test_scripts"
elif [ "${REQUIRE_RUNTIMES:-0}" = "1" ]; then
  echo "lib/micropython or lib/quickjs missing: run tools/runtimes/fetch.sh" >&2
  exit 1
else
  echo "script engines skipped (run tools/runtimes/fetch.sh to test MicroPython and QuickJS)"
fi
