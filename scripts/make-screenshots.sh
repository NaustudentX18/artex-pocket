#!/usr/bin/env bash
# Render every app view at 320x170 with demo fixtures (no network, no X server).
set -euo pipefail
cd "$(dirname "$0")/.."
BIN="build/linux-x86-64/Release/artex-pocket"
[ -x "$BIN" ] || { echo "build first: cpz-cmake --preset linux-x86-64 && cpz-cmake --build --preset linux-x86-64-rel"; exit 1; }
mkdir -p screenshot
VIEWS=(connect dashboard tasks task-detail new-task activity approvals approval-detail findings finding-detail traffic traffic-detail chat report llm system settings field field-wifi-scan field-monitor field-probe field-ble field-nmap field-sync)
for v in "${VIEWS[@]}"; do
  ARTEX_POCKET_SCREENSHOT="$v" "$BIN" >/dev/null 2>&1
done
cp screenshot/dashboard.png screenshot/01-dashboard.png
cp screenshot/task-detail.png screenshot/02-task.png
cp screenshot/approval-detail.png screenshot/03-approval.png
cp screenshot/finding-detail.png screenshot/04-finding.png
file screenshot/*.png | grep -v '320 x 170' && { echo "bad screenshot dimensions"; exit 1; } || true
echo "rendered ${#VIEWS[@]} views + 4 store screenshots in screenshot/"
