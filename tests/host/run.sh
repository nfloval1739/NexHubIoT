#!/usr/bin/env bash
# Runs the library on this computer as if it were each of the four boards.
# Usage: tests/host/run.sh [path to ArduinoJson/src]   (LIB=<other src folder> to test another version)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
lib=${LIB:-$here/../../src}
json=${1:-${ARDUINOJSON:-}}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
if [ -z "$json" ]; then
  git clone --quiet --depth 1 --branch v7.4.2 https://github.com/bblanchon/ArduinoJson.git "$out/json"
  json=$out/json/src
fi
flags="-std=gnu++17 -Wall -Wextra -DARDUINO=10819 -DARDUINOJSON_ENABLE_ARDUINO_STRING=1
  -DARDUINOJSON_ENABLE_ARDUINO_STREAM=0 -DARDUINOJSON_ENABLE_ARDUINO_PRINT=0 -DARDUINOJSON_ENABLE_PROGMEM=0 ${EXTRA:-}"
build_and_run() {
  local name=$1; shift
  { ${CXX:-c++} $flags "$@" -isystem "$here/stub" -isystem "$json" -I"$lib" "$here/test_library.cpp" "$lib"/*.cpp -o "$out/$name" && "$out/$name"; } > "$out/$name.log" 2>&1
}
status=0; pids=()
build_and_run esp32 -DESP32 & pids+=($!)
build_and_run esp8266 -DESP8266 & pids+=($!)
build_and_run picow -DARDUINO_ARCH_RP2040 -DPICO_CYW43_SUPPORTED=1 & pids+=($!)
build_and_run unor4 -DARDUINO_UNOR4_WIFI & pids+=($!)
for pid in "${pids[@]}"; do wait "$pid" || status=1; done
cat "$out"/*.log
exit $status
