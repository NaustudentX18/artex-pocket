# FogoPuter device verification results — 2026-12-23

Device came online at ~14:38 AEST (`100.89.232.19`, Tailscale direct via 192.168.4.11).

## Deploy
- `./scripts/verify-device.sh fogo@Fogoputer` installed `artex-pocket_0.1.0_rev1_arm64.deb` (later rebuilt versions deployed the same way).
- `/proc/fb` = `0 panel-mipi-dbid`; APPLaunch user unit active (system unit inactive); entry visible in launcher with icon (`device-screens/00-launcher.png`).
- `ldd /usr/bin/artex-pocket` -> ALL_LIBS_OK. RSS steady 14.7–15.5 MB (< 80 MB target).

## Live console (sleeper ARTEX 100.105.91.3:8787)
- Seeded operator JWT (0600) in `~/.config/artex-pocket/settings.conf`; app auto-authenticated: Dashboard shows `Connected | artex 0.7.2`, tasks/approvals/findings live counts (`device-screens/01-dashboard-live.png`).
- Tasks list and Task detail rendered live data (`02-tasks-live.png`, `03-task-detail-live.png`).
- Activity screen opened SSE stream: `cursor 66 | stream LIVE`, real planner/result events rendered (`04-activity-live.png`).
- Approvals list + Approval detail rendered live pending request (`05-approval-detail-live.png`); Deny flow verified from device with confirm dialog -> ARTEX history: `id 3 status denied decided_by human`, pending 1 -> 0.
- uinput virtual keyboard drove UI (F/X/Z/C as arrows, Enter/Esc); long-Esc (1 s hold) exited cleanly to APPLaunch.
- Fixed during device testing: activity DTO now maps `seq/summary/worker`; `findings` query uses `task_id`; status label truncation + footer reset on list pages.

## Field hardware
- **Wi-Fi scan (wlan0 managed)**: `iw dev wlan0 scan` returned real BSSIDs; app Field -> Wi-Fi scan: `done: 9 networks`, CSV written `captures/wifi/wifi-scan-1798001143-5451.csv` + manifest entry (`06-wifi-scan-live.png`). wlan0 stayed `managed`.
- **USB monitor + packet capture (wlan1, 0bda:0811)**: app started monitor on wlan1 (never wlan0): `wlan1` type monitor, channel hopped 100 -> 104 (5500/5520 MHz), two tcpdump children (text + pcap), pcap grew to 565 KB, live counts `frames 742 mgmt 71 data 12 ctrl 659, beacon 70` (`07-monitor-capture-live.png`). Stop restored `wlan1` to managed and killed tcpdump. SIGTERM while monitoring also restored managed + killed children after ProcessHandle fix.
- **BLE**: `btmgmt find` discovered devices (ResMed 918674, GXVSADAB, random/public MACs, RSSI).
- **nmap**: app Field -> nmap target 192.168.4.34 top100 -> 1 host, open 22/ssh 53/domain 445/microsoft-ds 5000/upnp; CSV written `captures/nmap/nmap-scan-...csv` + manifest (`08-nmap-live.png`).
- **Sync**: app uploaded nmap CSV to task #4 via `POST /api/chat/upload?scope=task&id=4` (multipart) -> file landed on sleeper at `/data/artex/data/tasks/4/main/uploads/nmap-scan-1798001478-9150.csv`; user activity recorded on task; capture marked `[synced]` in manifest (`09-sync-uploaded-live.png`). A second upload to the paused task uploaded the file but chat returned HTTP 409 (main agent busy); UI now marks the capture synced and reports `chat failed` instead of mislabelling the upload failed.
- Fixed during device testing:
  - `chunk_upload`: ARTEX v0.7.2 has no `/api/uploads/init`; switched to multipart `POST /api/chat/upload` + chat attachments (upload tests rewritten).
  - `parse_tcpdump_80211_line`: real tcpdump emits `-84dBm` without a space; counts were 0 before fix (regression test added).
  - `ProcessHandle`: `running()` drained the pipe and discarded output (frames stayed 0); `stop()` left children alive when sudo exited first; fixed with read-available drain fix + process-group SIGKILL sweep (test added).
  - Signal handlers for SIGINT/SIGTERM so app exit restores monitor mode and kills children.
- Not live-verified: probe sniffer screen capture (no probe frames observed in short window; parser host-tested), traffic ingest from CPZ, assets/scope push button live (payload builders host-tested; scope entry existed). Device hardware was left restored: wlan1 managed, wlan0 managed, no tcpdump, APPLaunch active, test tasks deleted, temp files removed. Device settings keep the 0600 JWT and `field_authorization_ack=1`.
