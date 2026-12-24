# FogoPuter device verification runbook (Plan 1 Task 12 + Plan 2 Task 7)

FogoPuter (`100.89.232.19`, MAC `f0:40:af:90:71:42`) was offline for the whole 2026-12-23 build
session. When it is powered on and visible in `tailscale status`, run:

```bash
cd /home/forest/Work/projects/artex-pocket
./scripts/verify-device.sh fogo@Fogoputer
```

That script checks reachability, prints `/proc/fb` + interfaces + tool availability, installs
`dist/artex-pocket_0.1.0_rev1_arm64.deb`, checks `ldd` for missing libs, verifies the APPLaunch
desktop entry/icon/binary, and restarts whichever APPLaunch scope is active.

## A. Live console verification (Plan 1 exit gate)

Sleeper ARTEX is live at `http://100.105.91.3:8787`; operator token is on the sleeper at
`/data/artex/.operator-token` (never copy the token to the CPZ except by logging in on-screen).
Admin username `ARTEX`; break-glass password on sleeper at `/data/artex/.admin-password` (0600).

On the device (APPLaunch entry "ARTEX Pocket"):
1. Connect screen: server URL `http://100.105.91.3:8787`, username `ARTEX`, password; Login.
2. Home shows health `v0.7.2`, Tasks count, Approvals count.
3. Tasks -> open a task -> Activity starts SSE stream (LIVE + cursor moving).
4. Approvals -> open detail -> verify full tool_input shown, default Enter = Deny; decide a pending
   request (confirm dialog).
5. Findings -> detail -> status/report/severity cycle, bindings, retest/deepen.
6. Traffic -> exchange detail headers masked, body preview; Chat send + stop; Report view + save.
7. LLM -> profiles list, pool; System -> skills/MCP/logs/health.
8. Check RSS: `ssh fogo@Fogoputer 'ps -o rss= -p $(pidof artex-pocket)'` (< 80 MB target).
9. Short Esc pops, long Esc exits cleanly to APPLaunch.
10. While APPLaunch is stopped for manual framebuffer capture, capture 320x170 screenshots and
    restart APPLaunch afterwards (`systemctl --user start APPLaunch.service` or system scope).

## B. Field hardware verification (Plan 2 exit gate)

Prereqs on device: `wlan0` builtin + USB Realtek adapter (`wlan1`, `0bda:0811`), `iw`, `tcpdump`,
`nmap`, `btmgmt`/`bluetoothctl`. Enable Field authorization ack in Settings before active tools.

1. **Wi-Fi scan** (`wlan0` managed): real SSIDs listed; CSV written under
   `~/.local/share/artex-pocket/captures/wifi/`; `wlan0` type stays managed (`iw dev wlan0 info`).
2. **Monitor + packet capture** (USB adapter only): start; verify `iw dev wlan1 info` shows
   `type monitor`, pcap grows, frame counts update, channel hop changes channel (`iw dev wlan1 info`),
   `wlan0` unchanged. Stop -> `wlan1` returns to `type managed`; `pgrep -a tcpdump` empty.
3. **Probe sniffer**: live probe list; CSV exported on stop; adapter restored.
4. **BLE scan**: devices listed (named/unnamed, RSSI); CSV exported.
5. **nmap**: scan an approved lab target (e.g. `192.168.4.20` or `192.168.4.0/24` top100); host/port
   lines + CSV; verify target input rejects shell metacharacters.
6. **Sync**: create/open a task (turbo:false, target_gate:true, scope for lab target); Field -> Sync:
   pending capture uploads + chat analysis; check activity on the task shows file analysis; push
   assets+scope; verify `GET /api/tasks/{id}/scope` and assets. Confirm no Authorization/Cookie
   values in uploaded traffic/headers.
7. **Memory/disk/cleanup**: RSS < 100 MB during capture; free space shown; prune; kill leftover
   processes; restore managed mode; remove temp files; restart APPLaunch. Write results here in a new
   `FogoPuter-RESULTS.md`.

## Blocked record (2026-12-23)
- `tailscale status`: `fogoputer ... idle; offline, last seen 1h ago`.
- `tailscale ping fogoputer`, `ping 100.89.232.19`, `ssh fogo@Fogoputer` all timed out.
- No hardware, install, or live-device claim is made.
