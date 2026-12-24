# ARTEX Pocket — build/verification notes (2026-12-23)

## Plan 0 (server) — complete
- ARTEX v0.7.2 at /data/artex, compose stack up, Tailscale-only bind 100.105.91.3:8787, UFW rule on tailscale0.
- Admin initialized; operator JWT 0600 at /data/artex/.operator-token. Break-glass password 0600 at /data/artex/.admin-password (deviation from "supplied interactively": automated session generated a 28-char password; stored locally, never printed/logged).
- All 7 Mac M6 profiles saved; `/api/llm/test` ok:true for every profile (latency 6.2-25.7s).
- Settings workers=1, traffic_capture/agent_traffic_binding/llm_record on, pool off, active default mac-cyber-tiel-35b; /api/skills lists rea.
- Smoke task vs 192.168.4.34:8088: target_fingerprint pending approved (allow_egress), activity cursor 38, tokens in 104408 / out 2227 / cache_read 81434, 11 LLM records, report rendered; task deleted + target removed. Details /data/artex/DEPLOY-NOTES.md.

## Plan 1 (console) — host complete; device pending
- Desktop build: cpz-cmake --preset linux-x86-64 + build (Release) — ok.
- Cross build: AArch64 binary; NEEDED libs all present in BSP (libfreetype6, libpng16, libjpeg62, zlib, libcurl4, libstdc++, libm, libgcc_s, libc).
- Host tests: 97 tests pass (94/94) via ./scripts/run-tests.sh (no LVGL).
- Screenshots: 24 views + 4 store screenshots, all exact 320x170, generated headlessly by scripts/make-screenshots.sh; visually inspected dashboard/task-detail/approval-detail/finding-detail/activity/approvals/field/field-sync; JA render checked.
- Package: dist/artex-pocket_0.1.0_rev1_arm64.deb; prepublish_check.py passed; no publish.
- Device FogoPuter (100.89.232.19, MAC f0:40:af:90:71:42): offline (last seen 1h) — SSH timed out. .deb install / live against sleeper ARTEX not performed.

## Plan 2 (field) — modules + host tests complete; hardware pending
- Implemented: field_capture/capture_store (JSONL manifest queue, prune/free-space), process_runner (argv-only, sudo -n), wifi_scan/iw parser, wifi_monitor (iw phy channels, hop plan, USB monitor-only selection refusing uplink, start/stop restore managed), tcpdump 802.11 packet parser/probe rows, ble_scan (btmgmt), nmap (validated targets, XML/grepable parse, CSV), artex_sync payload builders (assets/scope/traffic ingest with header masking), chunk_upload (SHA-256, init/PUT chunks/complete/chat, 512MiB cap, progress), UI field screens (wi-fi scan, monitor/capture, probe, BLE, nmap, captures, sync queue, push assets+scope).
- Tests: 38 field-slice assertions included in the 94 host tests (field store, wifi scan, iw phy/hop/tcpdump, BLE/nmap, sync payloads, upload flow against loopback mock).
- Not verified: real Wi-Fi/BLE/nmap/USB monitor hardware on FogoPuter, live device sync, memory RSS on device. FogoPuter offline.

## Device follow-up
- Prepared `scripts/verify-device.sh` (syntax checked; exits 2 with device-unreachable until FogoPuter is back) and `docs/evidence/2026-12-23/DEVICE-RUNBOOK.md` covering Plan 1 live console and Plan 2 hardware steps.
- Latest recheck: tailscale `fogoputer idle; offline, last seen 1h ago`; tailscale ping / ICMP / SSH timed out.

## FogoPuter verification (completed 2026-12-23 ~14:40-15:00 AEST)
Device came online; deployed `.deb`, ALL_LIBS_OK, launcher entry/icon visible, live console verified against sleeper ARTEX (dashboard, tasks, task detail, SSE activity cursor 66 LIVE, approval detail + live deny, long-Esc exit, RSS ~15 MB). Field hardware verified: wlan0 Wi-Fi scan (CSV+manifest), wlan1 USB monitor + hop + tcpdump pcap + counts + restore managed, btmgmt BLE devices, nmap top100 + CSV, multipart upload + chat to task. Fixed device-discovered bugs: tcpdump `dBm` format, ProcessHandle drain/group-kill, ARTEX multipart upload endpoint, activity DTO mapping, findings query path, status/footer UI, SIGTERM cleanup. Details: `FogoPuter-RESULTS.md` and `device-screens/`.
