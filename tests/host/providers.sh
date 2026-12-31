#!/usr/bin/env bash
# Requests and streams of the AI providers.  Uses the ArduinoJson that the
# firmware build downloaded, so it runs after "pio run".
#   bash tests/host/providers.sh .pio/libdeps/t_embed_ai/ArduinoJson/src
set -euo pipefail
cd "$(dirname "$0")/../.."
JSON="${1:-.pio/libdeps/t_embed_ai/ArduinoJson/src}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
g++ -std=gnu++17 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra -Wno-format \
    -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -DARDUINOJSON_ENABLE_ARDUINO_STREAM=1 -DARDUINOJSON_ENABLE_ARDUINO_PRINT=0 \
    -isystem "$JSON" -Itests/sim/stubs -Iinclude \
    tests/host/test_providers.cpp src/ai/AiProvider.cpp src/ai/ClaudeProvider.cpp src/ai/GeminiProvider.cpp \
    src/net/BodySink.cpp src/agent/JsonArgs.cpp src/agent/ToolSpecs.cpp src/voice/Codec.cpp src/lab/AudioTools.cpp \
    -o "$OUT/providers"
python3 tests/host/test_providers.py "$OUT/providers"
