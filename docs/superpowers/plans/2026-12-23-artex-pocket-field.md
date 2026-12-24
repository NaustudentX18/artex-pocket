# ARTEX Pocket Field Mode (Phase 2) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Use the CPZ's own hardware as an ARTEX field extension: onboard Wi-Fi scan, USB Realtek
monitor-mode probe/packet capture, Bluetooth scan, nmap host/port scan, and a capture-to-ARTEX sync
(assets, scope, traffic ingest, chunked workspace upload + main-agent chat analysis) over Tailscale.

**Architecture:** Reuse ThreatMatrix's (MIT) Python-free `ProcessRunner` + `iw`/`tcpdump`/nmap/BlueZ
patterns inside the same LVGL app. All captures are files under
`~/.local/share/artex-pocket/captures/<category>/` with a JSONL manifest; sync uses only existing
ARTEX APIs (no upstream changes). Hardware access is gated: `wlan0` stays managed (uplink); monitor
mode only on the USB adapter (`wlan1`, Realtek 8812AU/8821AU `0bda:0811`), restored to managed on
stop/exit.

**Tech Stack:** Linux `iw`, `tcpdump`, `btmgmt`/`bluetoothctl`, `nmap`, `curl`, evdev keyboard,
LVGL 9.5, libcurl chunked upload, cJSON.

**Spec:** `docs/superpowers/specs/2026-12-23-artex-pocket-design.md` §9, §10

## Global Constraints

- Phase 1 (server + console) must be complete and live-verified before starting Phase 2.
- Never put `wlan0` (default route/uplink) into monitor mode. Resolve the adapter by sysfs/driver
  (`ieu`-style vendor:product `0bda:0811` or monitor-capable `iw phy`), never a remembered name alone.
- All active/offensive actions are hardware-gated and per-session authorized: show the authorization
  acknowledgement once per app session (same as ThreatMatrix) before active tools; passive scan tools
  still show the interface in use.
- Always restore adapter to managed mode, stop channel hopper/tcpdump, and clean child processes on
  stop, screen pop, long-Esc, and SIGINT/SIGTERM (ThreatMatrix cleanup pattern). APPLaunch owns
  `/dev/fb0`; stop `APPLaunch.service` (user unit) only for manual framebuffer tests, restart after.
- Captures bounded: pcap rotate at 64 MiB; prune setting default 7 days; show free space before start;
  never fill the disk. Uploads capped 512 MiB combined (ARTEX chunk upload limit) and chunked
  (default chunk 8 MiB or server default; follow `POST /api/uploads/init` response chunk size).
- Use existing ARTEX APIs only: `POST /api/assets`, `POST /api/tasks/{id}/scope`,
  `POST /api/traffic/ingest`, `/api/uploads/*`, `POST /api/chat?task=`.
- MK real errors, no stubs; tests use recorded parser fixtures from real device captures (redact
  MACs/SSIDs if desired). Do not commit/push unless Forest explicitly asks; no `cpz-publish`.

---

### Task 1: Field data model, capture store, authorization gate

**Files:**
- Create: `src/model/field_capture.{h,cpp}` (`WifiObservation`, `ProbeObservation`, `PacketSummary`,
  `BleObservation`, `NmapHost`, `CaptureFile{id, category, kind, path, bytes, created_unix, synced}`)
- Create: `src/platform/capture_store.{h,cpp}` (create dirs, write CSV/JSONL manifest, list, prune,
  free space check)
- Create: `src/app/authorization_gate.{h,cpp}` (once-per-session ack stored in settings)
- Test: `tests/test_field_capture.cpp`

**Interfaces:**
- `CaptureStore::new_capture(category, kind, extension)` → unique prefix (timestamp+pid) like
  ThreatMatrix `new_loot_prefix`; `write_csv(path, header, rows)`; `list()` sorted newest; `prune(days)`;
  `free_bytes(dir)`.
- Manifest line: `{"id":"...","category":"wifi","kind":"packet_capture","path":"...","bytes":1234,"created":1700000000,"task_id":0,"synced":false}`.

- [ ] **Step 1: Failing tests**: unique prefix contains category/timestamp/pid; CSV escaping (commas,
  quotes, newlines); manifest append+list round-trip; prune removes only older than cutoff and never
  deletes unsynced unless `force`; free-space check rejects when below 32 MiB threshold.
- [ ] **Step 2: Implement** under `data_root()/captures`; atomic manifest writes; 0600 files.
- [ ] **Step 3: Run** `./scripts/run-tests.sh` (only new test first) → pass.

---

### Task 2: Onboard Wi-Fi scan (`wlan0`)

**Files:**
- Create: `src/platform/wifi_scan.{h,cpp}` (copy/adapt ThreatMatrix `src/model/wifi_scan.*` or parse
  `iw dev <if> scan` directly; if `iw` scan requires root, use `ProcessRunner::start(..., as_root=true)`
  like ThreatMatrix `src/platform/wifi_monitor.*`)
- Create: `src/view/screens/field_wifi_scan_screen.{h,cpp}`
- Test: `tests/test_wifi_scan.cpp` with `tests/fixtures/iw_scan.txt`

**Interfaces:**
- `parse_iw_scan(text)` → `vector<WifiObservation>{bssid, ssid, channel, freq_mhz, rssi_dbm, security}`
  sorted RSSI desc; `export_scan_csv(path, rows)`.
- Interface selection: `wireless_interfaces()` (reuse `platform::network.*`); prefer `wlan0` for
  managed scan; never monitor mode here.

- [ ] **Step 1: Failing parser test** with a fixture containing open/WPA2/WPA3/WPS/5 GHz/hidden SSID
  entries and one malformed block; assert count, channel/freq mapping, security labels, sorted order.
- [ ] **Step 2: Implement screen**: header interface name + "managed scan (passive)", list rows
  `SSID (BSSID) ch R RSSI sec`; `r` rescan; `e` export CSV to captures; status line shows count and
  file path; errors from `iw` shown (e.g., interface down → hint "Controls: wifi-adapter-on").
- [ ] **Step 3: Host tests pass; simulator screenshot `field-wifi-scan`.**

---

### Task 3: USB adapter monitor mode, probe sniffer, packet monitor (pcap)

**Files:**
- Create: `src/platform/wifi_monitor.{h,cpp}` and `src/model/wifi_packet.{h,cpp}` adapted from
  ThreatMatrix (parse `iw phy` channels, `make_hop_plan`, `parse_tcpdump_80211_line`,
  `channel_hop_script`); adapt interface selection to exclude the default-route iface from monitor.
- Create: `src/view/screens/{field_monitor_screen,field_probe_sniffer_screen,field_packet_monitor_screen}.{h,cpp}`
- Test: `tests/test_wifi_monitor.cpp` (`iw_phy.txt`, `tcpdump_lines.txt` fixtures)

**Interfaces:**
- `select_monitor_interface()`: returns USB adapter (`wlan1`-like) with monitor capability; refuses
  `default_route_interface()`; returns error text when none (e.g. "No USB monitor adapter; wlan1 absent").
- `monitor_start(iface)`: `iw dev <iface> set type monitor` then `ip link set <iface> up` (root via
  ProcessRunner); `monitor_stop(iface)`: `ip link set down`, `iw dev set type managed`, up; restore in
  destructor/signal handler.
- `channel_hop_script(iface)` from ThreatMatrix (dynamic channel list from `iw phy`); hop runs as child
  and is stopped on stop.
- `tcpdump -i <iface> -nn -l -e -w <pcap>` for packet monitor + a second lightweight text stream
  (`-w` pcap plus `-c`/counts via text parse or `tcpdump -nn -l -e` without `-w` when no pcap wanted);
  probe sniffer counts/filters probe requests from parsed lines, CSV rows.

- [ ] **Step 1: Failing tests**: `iw phy` parser excludes disabled channels, maps 2.4/5/6 GHz, hop
  plan interleaves 2.4/5; tcpdump line parser counts probe req/beacon/deauth/assoc; adapter selection
  refuses default-route iface.
- [ ] **Step 2: Implement screens**:
  - Monitor: interface line, state (starting/monitoring/stopped), frames count, pcap path/size, hop
    band summary; `Enter` start/stop; stop restores managed; on screen pop stop + restore.
  - Probe sniffer: live list of `SSID src RSSI` from probe requests; CSV export.
  - Packet monitor: live counts by type (mgmt/data/ctrl, probe/beacon/deauth), band summary, pcap path;
    `s` stop; rotate pcap at 64 MiB (stop/restart with new file).
- [ ] **Step 3: Host tests pass; simulator screenshots `field-monitor`, `field-probe`, `field-packet`.**
  Real-hardware verification in Task 7.

---

### Task 4: Bluetooth scan and nmap host/port scan

**Files:**
- Create: `src/platform/ble_scan.{h,cpp}` (adapt ThreatMatrix `ble_scan.*` / `ble_advert.*` using
  `btmgmt find -l` or `bluetoothctl scan on` parse), `src/platform/nmap_scan.{h,cpp}` (adapt
  ThreatMatrix `nmap_hosts.*`; `nmap -oX - -T4` or `-oG -` host/port parse)
- Create: `src/view/screens/{field_ble_screen,field_nmap_screen}.{h,cpp}`
- Test: `tests/test_field_scans.cpp` (`btmgmt.txt`, `nmap.xml` fixtures)

**Interfaces:**
- `parse_btmgmt_find(text)` → `vector<BleObservation>{mac, name, rssi, flags, vendor?}`;
  `parse_nmap_hosts(text)/parse_nmap_xml(xml)` → `vector<NmapHost>{addr, hostnames, open_ports[{port,proto,service}]}`.
- CSV/XML export into captures; nmap target input textarea requires valid host/CIDR (validate, reject
  shell metacharacters; argv-only ProcessRunner — never shell).

- [ ] **Step 1: Failing parser tests** with fixtures (ble devices incl. unnamed + tracker flags; nmap
  with open/closed ports + hostnames).
- [ ] **Step 2: Implement screens**: BLE list (MAC, name, RSSI, flags), start/stop, export CSV; nmap
  target input (`192.168.4.0/24`, host), port preset (top 100 / full), run/stop, host list with open
  ports, export XML/CSV. Authorization ack required before active scan.
- [ ] **Step 3: Tests pass; screenshots `field-ble`, `field-nmap`.**

---

### Task 5: ARTEX sync payloads (assets, scope, traffic)

**Files:**
- Create: `src/model/artex_sync.{h,cpp}` (pure payload builders; no network)
- Test: `tests/test_artex_sync.cpp`

**Interfaces (exact API bodies, verified in source 2026-12-23):**
- `build_assets_body(task_id, wifi_rows, nmap_hosts)` → `POST /api/assets` body
  `{"task_id":<id>,"assets":[...]}` with `server/assets.go` types:
  - `{"type":"ip","ip":"192.168.4.20","bound_domains":[],"open_ports":[{"port":80,"service":"http"}]}`
    (`db.PortService` has exactly `port` int and `service` string — no protocol field).
  - `{"type":"service","url":"http://192.168.4.20:80/","service_ip":"192.168.4.20","technologies":[]}`
    for HTTP services (a non-empty `url` selects `UpsertHTTPService`).
  - `{"type":"service","ip":"192.168.4.20","port":22,"service_name":"ssh"}` for non-HTTP services
    (empty `url` selects `UpsertOtherService`).
  - Optional `{"type":"root_domain","domain":"example.lan"}` for discovered domains.
  - Response: `{"results":[{"index":0,"id":12,"type":"ip"}],"errors":[{"index":1,"error":"..."}]}`;
    show errors to the operator.
- `build_scope_body(kind, value, reason)` → `POST /api/tasks/{id}/scope`
  `{"kind":"ip|root_domain|subdomain|cidr|company","value":...,"reason":"ARTEX Pocket field capture"}`;
  max 2 scope rows per sync plan prompt (operator selects which hosts).
- `build_traffic_ingest_body(exchanges)` → `POST /api/traffic/ingest`
  `{"exchanges":[{"method":"GET","url":"http://...","status":200,"requestHeaders":{...},
  "requestBody":"...","responseHeaders":{...},"responseBody":"..."}]}`
  (exact `traffic.ExternalExchange` tags; response `{"ingested":N,"failed":M}`, 32 MiB cap, `url`
  must parse with non-empty host, `method` non-empty valid header token, headers validated).
  Mask Authorization/Cookie before upload (default mask).
- Validation: dedupe by host/port; strip empty rows; cap request body 32 MiB.

- [ ] **Step 1: Failing tests** for each builder: exact JSON structure/keys, dedupe, caps, scope kind
  whitelist, empty input → error not empty body; ExternalExchange key match asserted against a
  struct-tag list copied from the ARTEX source.
- [ ] **Step 2: Implement** with cJSON; expose `std::string` bodies + human-readable summary
  ("12 hosts, 3 open ports, 2 scope entries").
- [ ] **Step 3: Tests pass.**

---

### Task 6: Chunked upload + chat analysis + Sync screen with offline queue

**Files:**
- Create: `src/platform/chunk_upload.{h,cpp}`, `src/view/screens/field_sync_screen.{h,cpp}`,
  `src/viewmodel/sync_model.*`
- Test: `tests/test_upload_flow.cpp` (mock server implementing upload + chat endpoints)

**Interfaces (verified in `server/chunkupload.go`):**
- Upload flow (use `target:"chat"`, `scope:"task"`, `id:<taskId>` — it auto-creates `uploads/` and
  returns the chat attachment to send; `workspace` target requires the directory to exist):
  1. `POST /api/uploads/init {"target":"chat","scope":"task","id":"<taskId>","filename":"<name>","totalSize":N,"chunkSize":C,"sha256":"<hex>"}`
     → `{"uploadId":"<hex32>","chunkSize":C,"totalChunks":T,"maxConcurrency":M}`. Use the returned
     `chunkSize` (server may default it when 0; `C` must be 1..maxChunkSize).
  2. `PUT /api/uploads/{id}/chunks/{index}` with the raw chunk bytes (exact expected size per chunk:
     full `chunkSize` except the last = remainder; no multipart) → `{"index":i,"size":bytes,"sha256":"<hex>"}`.
     Repeat for all chunks (respect `maxConcurrency`; sequential is fine); progress 0..100.
  3. `POST /api/uploads/{id}/complete` (empty body) → `{"attachment":{"name","path":"uploads/<name>","size","abs"},"sha256":"<actual>"}`.
  4. `POST /api/chat?task=<id> {"message":"ARTEX Pocket field capture uploaded: <name> (<kind>). Analyze it within the task scope and record findings with evidence.","attachments":[<attachment from step 3>]}`.
     The task's main agent reads the file with its Read/Bash tools; answer/steps stream as activity.
- Queue item state: `pending → uploading(progress) → uploaded → chat_sent → error(msg)`, persisted in
  manifest; retry on demand; delete local capture only after explicit confirm.
- Sync screen: pick capture(s) → pick ARTEX task (from cached/refreshed task list) → options
  (assets + scope + traffic for scan captures; upload+chat for pcap/CSV; HTTP ingest for fetch
  captures) → summary counts → apply with progress; errors shown with server `{error}` text; keep
  queue on failure. Offline: enqueue when `GET /api/health` fails; retry when back.

- [ ] **Step 1: Failing mock-server tests**: login+task pick; upload init/chunks/complete order and
  chunk boundaries (file 10 MiB with 4 MiB chunks → 3 PUTs indexed 0..2); SHA256 matches; progress
  monotonic; chat message posted after complete; error on 413/500 keeps item pending with error;
  offline branch keeps queue and retries later.
- [ ] **Step 2: Implement**; uploads run on the HTTP worker thread, progress via inbox; never blocks
  UI; caps at 512 MiB and checks free space; cancel aborts curl and marks error.
- [ ] **Step 3: Tests pass; screenshot `field-sync`.**

---

### Task 7: Hardware verification on FogoPuter + cleanup

**Files:** evidence in `docs/evidence/2026-12-23/`; update `docs/BUILD-HANDOVER.md` and PUBLISH notes.

- [ ] **Step 1: Bring device online and inspect**

```bash
ping -c1 FogoPuter || true      # or resolve by MAC f0:40:af:90:71:42 via tailscale status / arp
ssh fogo@Fogoputer 'hostname; cat /proc/fb; ls /sys/class/net; iw dev 2>/dev/null | grep -E "Interface|type"; command -v iw tcpdump nmap btmgmt bluetoothctl curl python3'
```

Expected: `panel-mipi-dbid` in `/proc/fb`; `wlan0` (builtin) + USB adapter (e.g. `wlan1`); commands
present. If USB adapter absent, report and skip only the monitor-mode steps; do not fake them.

- [ ] **Step 2: Deploy the updated `.deb`, stop APPLaunch for manual runs, verify each tool live**

Run on device: Wi-Fi scan (real SSIDs in list, CSV written); monitor mode on USB adapter only
(`iw dev wlan1 info` shows type monitor; `tcpdump`/pcap grows; frames counted; channel hop changes
channels; `wlan0` unchanged); probe sniffer sees probe requests; packet monitor counts by type; BLE
scan lists devices; nmap scans a local lab target (`192.168.4.0/24` or Forest-approved host) and
writes XML/CSV. Stop each tool and confirm `wlan1` returns to managed mode and no child processes
remain (`pgrep -a tcpdump`, `iw dev wlan1 info`). Capture framebuffer screenshots as evidence;
restart APPLaunch at the end.

- [ ] **Step 3: Sync live to sleeper ARTEX**

Create a test task with `turbo:false,target_gate:true` and scope for the lab target; from CPZ sync:
assets → check `GET /api/tasks/{id}/assets`/asset-refs; scope row visible; traffic ingest → exchange
visible in `/api/traffic`; upload pcap + chat message → main agent activity shows file analysis and
any recorded finding; confirm no secret headers uploaded (masked). Approve target gate/intercept from
CPZ if pending. Verify report includes any new finding.

- [ ] **Step 4: Memory/disk + cleanup**

Check RSS (< 100 MB during capture; capture runs as child `tcpdump`, not in-process), free space,
prune old captures; kill leftover processes; restore managed mode; remove device temp files; restart
APPLaunch; record results/evidence in `docs/evidence/2026-12-23/FIELD-NOTES.md`.

**Phase 2 exit gate:** all hardware tools verified with evidence on FogoPuter; USB adapter restored;
sync verified against sleeper ARTEX; no secrets uploaded/logged; temp files cleaned; notes written.
