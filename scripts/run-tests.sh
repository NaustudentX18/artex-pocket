#!/usr/bin/env bash
# Host unit tests (no LVGL). Compiles all non-UI sources + tests into one binary.
set -euo pipefail
cd "$(dirname "$0")/.."

OUT="build/host-tests"
mkdir -p "$OUT"
BIN="$OUT/artex-pocket-tests"

shopt -s nullglob
SOURCES=(
  third_party/cjson/cJSON.c
  src/model/*.cpp
  src/app/settings_store.cpp
  src/viewmodel/app_viewmodel.cpp
  src/platform/paths.cpp
  src/platform/backlight.cpp
  src/platform/key_map.cpp
  tests/mock_server.cpp
  src/platform/http_client.cpp
  src/platform/sse_client.cpp
  src/platform/capture_store.cpp
  src/platform/wifi_scan.cpp
  src/platform/wifi_monitor.cpp
  src/platform/ble_scan.cpp
  src/platform/nmap_scan.cpp
  src/platform/chunk_upload.cpp
  src/platform/process_runner.cpp
  tests/test_*.cpp
)
# Filter to existing files (some modules land in phases).
EXISTING=()
for f in "${SOURCES[@]}"; do
  [ -f "$f" ] && EXISTING+=("$f")
done

g++ -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter \
  -I src -I src/model -I src/platform -I tests -I third_party/cjson \
  "${EXISTING[@]}" -lcurl -lpthread -o "$BIN"

"$BIN" "$@"
