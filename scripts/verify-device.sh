#!/usr/bin/env bash
# Deploy ARTEX Pocket to FogoPuter and run the automated preflight checks.
# Hardware field checks are interactive (see docs/evidence/2026-12-23/DEVICE-RUNBOOK.md).
# Usage: ./scripts/verify-device.sh [user@host]
set -euo pipefail
cd "$(dirname "$0")/.."

HOST="${1:-fogo@Fogoputer}"
DEB="dist/artex-pocket_0.1.0_rev1_arm64.deb"
[ -f "$DEB" ] || { echo "missing $DEB — run cpack --preset cp0-cross-deb first"; exit 1; }

echo "== resolving device =="
if ! timeout 6 ssh -o BatchMode=yes -o ConnectTimeout=5 "$HOST" 'true' 2>/dev/null; then
  echo "device unreachable: $HOST (FogoPuter MAC f0:40:af:90:71:42; check power + tailscale status)"
  exit 2
fi

echo "== preflight =="
ssh -o BatchMode=yes "$HOST" 'hostname; cat /proc/fb; ls /sys/class/net; iw dev 2>/dev/null | grep -E "Interface|type" || true; command -v iw tcpdump nmap btmgmt bluetoothctl curl python3 || true'

echo "== copy + install =="
scp "$DEB" "$HOST:/tmp/artex-pocket.deb"
ssh "$HOST" 'sudo -n dpkg -i /tmp/artex-pocket.deb && rm -f /tmp/artex-pocket.deb'
ssh "$HOST" 'ldd /usr/bin/artex-pocket | grep -q "not found" && echo MISSING_LIBS || echo ALL_LIBS_OK'
ssh "$HOST" 'dpkg-deb -c /dev/null 2>/dev/null || true; ls -l /usr/share/APPLaunch/applications/artex-pocket.desktop /usr/share/APPLaunch/share/images/artex-pocket.png /usr/bin/artex-pocket'

echo "== APPLaunch unit scope =="
ssh "$HOST" 'systemctl --user is-active APPLaunch.service 2>/dev/null || echo user-unit-inactive; systemctl is-active APPLaunch.service 2>/dev/null || echo system-unit-inactive'

echo "== restart APPLaunch to pick up entry =="
ssh "$HOST" 'if systemctl --user is-active --quiet APPLaunch.service 2>/dev/null; then systemctl --user restart APPLaunch.service; elif systemctl is-active --quiet APPLaunch.service 2>/dev/null; then sudo -n systemctl restart APPLaunch.service; else echo "APPLaunch unit not active"; fi'

echo "Deploy + preflight complete. Now follow DEVICE-RUNBOOK.md for live console and field hardware checks."
