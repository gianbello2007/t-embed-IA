#!/usr/bin/env bash
# Builds and runs the host-side unit tests (pure logic, no hardware) with
# AddressSanitizer and UndefinedBehaviorSanitizer.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${TMPDIR:-/tmp}/t-embed-host-tests"
mkdir -p "$OUT"
FLAGS=(-std=gnu++17 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra
       -Itests/host/stubs -Iinclude)

g++ "${FLAGS[@]}" tests/host/test_editor.cpp src/editor/TextBuffer.cpp src/editor/Syntax.cpp \
    src/editor/LineDiff.cpp -o "$OUT/test_editor"
"$OUT/test_editor"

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
g++ "${FLAGS[@]}" tests/host/cdc_sim.cpp src/usb/TransferProtocol.cpp -o "$OUT/cdc_sim"
python3 tests/host/test_transfer.py "$OUT/cdc_sim"
