# ARTEX Pocket — Design Spec

Date: 2026-12-23
Status: approved direction (Forest answered the architecture questions); no code written yet.
Related: [`../../RESEARCH.md`](../../RESEARCH.md)
Plans: [`../plans/2026-12-23-artex-server-bootstrap.md`](../plans/2026-12-23-artex-server-bootstrap.md),
[`../plans/2026-12-23-artex-pocket-console.md`](../plans/2026-12-23-artex-pocket-console.md),
[`../plans/2026-12-23-artex-pocket-field.md`](../plans/2026-12-23-artex-pocket-field.md)

## 1. Goal and success criteria

Give the Cardputer Zero **full-featured operator access** to a real ARTEX instance (tasks, live
agent activity, approvals, findings/evidence, traffic, chat, reports, LLM/system state) and, in
Phase 2, use the CPZ's **own hardware** (onboard Wi-Fi, USB Realtek monitor-mode packet sniffer,
Bluetooth, keyboard) as a field capture/sync endpoint for ARTEX. All model inference runs on the
Mac Mini M6 llama-swap; nothing heavier than the LVGL app runs on the CPZ.

Success criteria:
- **Phase 0:** ARTEX v0.7.2 running on the sleeper over Tailscale; all compatible Mac M6 models saved
  as ARTEX LLM profiles; a real task completes with activity/findings visible via API; setup/LLM
  commands documented; no model key printed or stored on the CPZ.
- **Phase 1:** `ARTEX Pocket` `.deb` installs into `/usr/share/APPLaunch` with icon and `.desktop`;
  from the 320×170 UI an operator can log in, browse/create/control tasks, watch live activity,
  approve/deny pending intercepts with full command detail, triage findings and evidence, read
  traffic and reports, chat with a task's main agent, and see/select LLM profiles; host unit tests
  and simulator screenshots pass; live-device test against sleeper ARTEX passes.
- **Phase 2:** on-device Wi-Fi scan, monitor-mode probe/packet capture (USB adapter), Bluetooth scan,
  nmap scan work with hardware gating; captures upload/sync into an ARTEX task; verified on
  FogoPuter.

Non-goals: running PostgreSQL/Docker/ARTEX server on the CPZ; rendering the ARTEX web UI; hosting
models; publishing to the Store without an explicit ask; replicating every admin editor (browser
view, notification channel editor, proxy-rule editor) in v1 — read-only views where listed.

## 2. Decisions

- **D1 Hybrid** — Phase 1 console talks to sleeper ARTEX; Phase 2 field mode syncs into ARTEX.
- **D2 Host** — sleeper (`100.105.91.3`) runs ARTEX under `/data/artex` via Docker Compose; bind
  8787 on the Tailscale IP only; UFW rule on `tailscale0`.
- **D3 Models** — Mac M6 `http://100.111.188.117:11435/v1`, bearer auth, all 7 usable models saved as
  LLM profiles, default `mac-cyber-tiel-35b` (262k ctx, offensive-tuned; verify in Phase 0; alternate
  `mac-qwen4-uncensored`); one model per task to avoid matrix evictions; `workers=1` initially.
- **D4 Security defaults** — creation from CPZ always sends `"turbo": false` and explicit
  `"target_gate": true`; approvals require opening detail + confirm; never auto-approve; credentials
  are never logged; Bearer token stored 0600; password never persisted.
- **D5 App stack** — C++17 + LVGL 9.5 + libcurl (BSP `libcurl.so.4`) + vendored cJSON 1.7.19 (MIT);
  CMake presets copied from ThreatMatrix pattern; desktop SDL simulator for tests/screenshots.
- **D6 Name/license** — display `ARTEX Pocket`, slug `artex-pocket`, AGPL-3.0-only; ThreatMatrix
  (MIT) patterns reused with attribution. Verify share code uniqueness before any publish.
- **D7 REA** — REA was used to inspect the shipped artifact (see RESEARCH §1). The CPZ app displays
  ARTEX skills (including `rea`) under System; wiring ARTEX's `Dockerfile.mcp-rea` MCP container is
  a documented optional later step, not in Phase 1/2 scope.
- **D8 Field sync** — use existing ARTEX APIs only: `POST /api/assets`, `POST /api/tasks/{id}/scope`,
  `POST /api/traffic/ingest` (HTTP exchanges), chunked upload to task workspace + `POST /api/chat`
  to have the main agent analyze captures and record findings. No upstream fork.
- **D9 Storage** — settings `~/.config/artex-pocket/settings.conf` (0600 if token present); data
  `~/.local/share/artex-pocket/` (`exports/`, `captures/`, `cache/`); cap caches and responses.
- **D10 i18n** — English, Japanese, Simplified Chinese like ThreatMatrix; default follows system.

## 3. Architecture

```mermaid
flowchart LR
  subgraph CPZ["Cardputer Zero — ARTEX Pocket (C++17 / LVGL 9.5, 320x170)"]
    UI[LVGL screens] --> VM[AppViewModel / state]
    VM --> API[HTTP client libcurl]
    VM --> SSE[SSE client thread]
    VM --> CFG[Settings store 0600]
    VM --> FIELD[Field mode: tools + captures (Phase 2)]
  end

  subgraph SLEEPER["sleeper (omarchy, Tailscale 100.105.91.3)"]
    ARTEX["ARTEX v0.7.2 :8787 (Go + embedded UI)"]
    PG[(PostgreSQL 16)]
    RUN[artex-runner + Docker sandbox Kali workers]
    PROXY[MITM recording proxy :8788]
    ARTEX --> PG
    ARTEX --> RUN
    ARTEX --> PROXY
  end

  subgraph MAC["Mac Mini M6 (Tailscale 100.111.188.117)"]
    LS["llama-swap :11435 (OpenAI-compatible, bearer)"]
  end

  API -- "REST + SSE over Tailscale (WireGuard)" --> ARTEX
  FIELD -- "captures / assets / traffic ingest / chat upload" --> ARTEX
  ARTEX -- "OpenAI-compatible /v1" --> LS
```

Data flow:
- UI thread owns LVGL and state. A single HTTP worker thread (plus one SSE thread per active
  screen) performs libcurl calls and posts results through a mutex-protected inbox; an `lv_timer`
  drains it on the UI thread (same pattern as ThreatMatrix `ProcessRunner`). No LVGL calls from
  worker threads.
- Token: login once on CPZ (`POST /api/auth/login`), store JWT only. 401 → clear token and route to
  Connect screen. No silent password storage.
- Polling: dashboard/tasks/approvals refresh on screen open, on pull/refresh key, and every 15 s
  while visible (paused when another screen is active or streaming). Activity screen uses SSE with
  `since` cursor + `Last-Event-ID` semantics (send `Last-Event-ID` header on reconnect).
- State cache: bounded; task list ≤ 100 rows; activity ring ≤ 200 entries × ≤ 500 chars; bodies
  fetched per view and truncated at 32 KiB with an explicit "truncated" marker + offset fetch.

## 4. Screen map (320×170)

Common chrome: 16 px top bar (screen title, connection dot, pending-approval badge, clock);
keyboard hints bar at bottom for modal/detail screens. Short `Esc` = back one level; long `Esc`
(≥800 ms) = exit app cleanly. PrintScreen long hold optional screenshot (device capture parity).
Lists use LVGL focus groups + `↑/↓/Enter`; search/filter uses an `lv_textarea` with the CPZ
keyboard. Text sizes: Montserrat 10 body, 12 values, 14 titles; CJK 14/16 when language is CJK.

| # | Screen | Content (320×170) | Actions / keys |
| --- | --- | --- | --- |
| 1 | Connect / Login | Server URL, username, password (masked), health line (`artex v0.7.2`, isolation state) | `Enter` connect → `GET /api/health` then login; saves URL/token; error text inline; first-run when no server URL |
| 2 | Home / Dashboard | Server status, pending approvals count, running/paused tasks, findings totals (crit/High/Med/Low), active LLM profile + pool state | menu: Tasks, Approvals, Findings, Traffic, Chat, Report, System, Field (Phase 2), Connect/Logout |
| 3 | Tasks | scroll list: id, name/description, status, goals met/total, paused/queued/stalled/turbo/approval icons; filter text | Enter detail; `n` new task; `r` refresh; filter |
| 4 | New Task | 3-step wizard: (1) goal + description (textarea), (2) LLM profile chain (multi-select ordered; default active), (3) safety options (target gate ON, turbo OFF default, timeout, coverage mode, task mode) → confirm summary | explicit `turbo`/`target_gate` sent; create → detail |
| 5 | Task Detail | status, id/name, goals met/total, coverage %, tokens/cost, LLM profile + failover state, timer; menu rows | Pause/Resume/Resume planning, Extend, LLM chain, Scope, Goals, Intents, Activity, Approvals(task), Findings(task), Chat, Report, Target gate/Turbo toggles, Retarget, Delete/Archive |
| 6 | Live Activity | SSE stream lines (kind-colored, session label), cursor id, pause/resume tail, jump-to-history | scroll, Enter on row → detail text; `s` toggle stream; auto-reconnect with backoff |
| 7 | Approvals | pending list: risk badge (score/level), task, agent, tool, target/command summary; refresh | Enter detail; `a` allow (confirm), `d` deny (confirm), `e` toggle allow_egress, `w` always-allow (creates rule), `b` batch allow/deny selected; filter by task |
| 8 | Approval Detail | full tool name, agent, task, reason, risk reasons, complete `tool_input` JSON (scrollable, argv/command highlighted), sandbox egress note | explicit buttons: Deny (default focus), Allow, Allow+egress, Always-allow rule; show result/error |
| 9 | Findings | list: severity badge, status, verification, name/vulnclass, task/asset; filters severity/status/verification/task | Enter detail; `s` status cycle? (explicit picker), `x` export; paging |
| 10 | Finding Detail | name/class/severity/confidence, verification + POE, summary, evidence quotes, assets, traffic bindings count | scroll; open traffic binding/body preview; edit status/report_state/severity; Retest, Deepen, Lineage, Delete; save report |
| 11 | Traffic | list: time, method, status, host+path; filters host/method/status/q | Enter exchange detail: request/response headers + body preview (truncated, masked auth headers), replay, export HAR |
| 12 | Chat | main-agent transcript (from activity + messages), input textarea, busy indicator, session selector | send `POST /api/chat?task=`, stop, new session; steps/answer via SSE |
| 13 | Report | task report markdown text (GET /api/report?task=), scroll | save to data dir; export findings (md/csv/json) |
| 14 | LLM / System | LLM profiles list (name, model, ctx K, default/active), pool chain state; reset breaker, set active; read-only lists: skills, MCP, health/isolation, logs tail | select profile; optional profile edit (model/ctx/effort) guarded |
| 15 | Settings | server URL, username (token cleared), language, brightness, screensaver, data dir usage, about/license | save; logout; clear cache |
| 16 | Field (Phase 2) | tools: Wi-Fi Scan, Monitor/Sniffer, Probe Sniffer, Packet Monitor, BLE Scan, nmap Host/Port, Capture list, Sync | start/stop tools (hardware-gated); sync capture to ARTEX task (upload + chat/ingest) |

Navigation stack mirrors ThreatMatrix `ScreenManager`: push/pop with `Esc`; root screen exit on long
`Esc`. Modal dialogs (confirm destructive, approval) trap focus and default to the safe choice.

## 5. CPZ client module layout

```
src/
  main.cpp
  app/            application.cpp, screen_manager.*, settings_store.*, i18n.*, asset_manager.*
  platform/       http_client.* (libcurl), sse_client.*, paths.*, settings file IO,
                  linux_input.*, framebuffer.*, screenshot_service.*, process_runner.* (Phase 2),
                  wifi_monitor.* / ble_scan.* / nmap_hosts.* (Phase 2)
  model/          art_dto.* (Task, Finding, Pending, Activity, LLMProfile...),
                  json_util.* (cJSON RAII), sse_parser.*, api_paths.*, state_store.*,
                  field_capture.* (Phase 2)
  viewmodel/      app_viewmodel.* (connection, tasks, approvals, findings, traffic, chat, llm)
  view/           screens/* (table above), widgets/* (focus_list, badge, text_view, confirm_dialog)
tests/            host tests + mock HTTP/SSE server
third_party/cjson cJSON.c/h (MIT 1.7.19), license file
scripts/          run-tests.sh, make-screenshots.sh, deploy-device.sh
cmake/            cm0-package.cmake, templates/artex-pocket.desktop.in, toolchains/...
assets/           images/artex-pocket.png, fonts/
config/           artex-pocket.conf
```

`platform::HttpClient` (single-flight worker thread):
- `Request{method, path_or_url, body, headers, timeout_ms, max_response_bytes}`;
  `start(request, callback)`; `cancel()`; callback invoked via inbox drain on UI thread.
- Bearer header added automatically when token set; `Content-Type: application/json` for bodies.
- Response `{status, body, error}`; non-2xx parses `{error}`; 401 triggers global auth-expired
  event; timeout default 15 s, configurable (report/export 60 s); TLS verification enabled for https.
- Max response cap default 1 MiB; 2 MiB for report; streaming downloads (exports) write to file
  via callback with cap configurable.

`platform::SseClient`:
- libcurl easy handle on dedicated thread, `CURLOPT_WRITEFUNCTION` feeds a line buffer
  (`sse_parser`), emits events `{id, data}` to inbox; comment lines (`: ok`) reset idle watchdog;
  reconnect with backoff 1/2/4/8 s capped 30 s, sends `Last-Event-ID` and `?since=`; abort safe via
  atomic cancel flag checked in write callback + `CURLOPT_XFERINFOFUNCTION`; 401 stops and signals
  auth-expired.
- Parses multi-line `data:` joining with `\n`; ignores unknown fields.

`model/json_util`: RAII wrapper around cJSON parse/print; strict validation helpers returning
`std::optional`; URL-encode helper for query values; no exceptions across thread boundary.

`platform` settings: key=value file like ThreatMatrix; fields: `server_url`, `username`, `token`,
`language`, `brightness_percent`, `screen_timeout_seconds`, `last_task`, `tls_verify`, `field_*`
(Phase 2). Write atomically with 0600 when token present; never store password.

## 6. API contracts (implementation-facing)

All requests `Authorization: Bearer <token>` unless noted. Base URL default
`http://100.105.91.3:8787` (editable). JSON bodies compact; send all booleans explicitly.

- **Login**: `POST /api/auth/login {"username":"<u>","password":"<p>"}` → `{token}`.
- **Health**: `GET /api/health` (public) → `{ok,service,version,build,isolation}`.
- **Tasks**: `GET /api/tasks` → `{tasks,active}`; `GET /api/tasks/{id}`; `POST /api/tasks` body:
  `{"name":"","description":"<d>","goal":"<g>","llm_profile_ids":[<ids>],"llm_rotate":false,
  "source_task_ids":[],"company_ids":[],"timeout_seconds":<n>,"seed_first_intent":false,
  "plan_heartbeat_seconds":0,"coverage_enabled":true,"task_mode":"goal",
  "intercept_rules":[],"credentials":[],"target_gate":true,"turbo":false}`.
  `POST /api/tasks/{id}/control {"action":"pause|resume|resume_planning"}`;
  `POST /api/tasks/{id}/extend {"seconds":<n>}`;
  `PUT /api/tasks/{id}/llm {"llm_profile_ids":[...],"active_llm_profile_id":<id|null>,"llm_rotate":false}`;
  `PATCH /api/tasks/{id} {"target_gate":bool}` or `{"turbo":bool}`;
  `DELETE /api/tasks/{id} {"delete_assets":false,"delete_traffic":false,"delete_files":false,"delete_findings":false}`
  (require confirm; show what will be deleted).
- **Goals**: `GET /api/tasks/{id}/goals` → `{goals}`; add/edit/waive/delete as in RESEARCH §2.
- **Activity**: `GET /api/exploration/activity?task=<id>&limit=<n>&since=<n>` → `{items,cursor}`.
  SSE `GET /api/exploration/activity/stream?task=<id>&since=<n>` headers `Accept: text/event-stream`,
  `Authorization: Bearer ...`, optional `Last-Event-ID`.
- **Approvals**: `GET /api/intercept/pending` → `{pending}` (no task filter server-side — filter rows
  by `task_id` client-side or use `GET /api/intercept/task/{taskID}` family); detail
  `GET /api/intercept/pending/{id}`; decide `POST /api/intercept/pending/{id}/decide
  {"decision":"allowed|denied","allow_egress":false}`; batch `POST /api/intercept/pending/batch-decide
  {"ids":[...],"decision":"...","allow_egress":false}`; always-allow
  `POST /api/intercept/pending/{id}/always-allow`; history `GET /api/intercept/history`.
  For `allow_egress:true`, show the server's `egress_granted` / `egress_error` result; otherwise
  remind that sandbox egress needs a Task Scope entry.
- **Findings**: `GET /api/exploration/findings?severity=&status=&verification_status=&task_id=&q=&page=&limit=`
  → `{items,total,page,page_size}` (global); with `task=<id>` → task array (client paginates).
  `GET /api/exploration/findings/{id}?context_task=<task>`; `PATCH` fields; `GET .../traffic`;
  `GET .../traffic/{binding}/body?side=&offset=`; `POST .../retests {"notes":"..."}`;
  `POST .../deepen {"description":"..."}`; `GET .../lineage`; export
  `GET /api/exploration/findings/export?format=md-single|csv|json&scope=filtered|all|selected`.
- **Traffic**: `GET /api/traffic?page=&size=&host=&method=&q=&status=`; `GET /api/traffic/exchange?id=`;
  `POST /api/traffic/replay`; `GET /api/traffic/export/har?...` (stream to file).
- **Chat**: `POST /api/chat?task=<id> {"message":"..."}` → 202 accepted (answer arrives in activity)
  or 200 rule reply; `GET /api/tasks/{id}/chat/status`; `POST /api/tasks/{id}/chat/stop`;
  `GET /api/exploration/main-sessions?task=`; `POST /api/exploration/main-session/new?task=`.
- **Report**: `GET /api/report?task=<id>` raw text.
- **LLM**: `GET /api/llm/profiles` → `{profiles}`; `POST /api/llm/profiles` (create/update; api_key
  blank on update keeps existing); `POST /api/llm/profiles/active {"id":<id>}`;
  `POST /api/llm/profiles/reload`; `GET /api/llm/pool`; `POST /api/llm/pool/reset {"id":<id>}`;
  `POST /api/llm/test {provider,model,base_url,api_key,...}` for Phase 0.
- **System**: `GET /api/skills`, `/api/mcp`, `/api/logs?limit=`, `/api/settings` (read-only on CPZ
  except optional `workers` not needed after setup).

## 7. Safety and UX invariants

1. **No accidental autonomy**: New Task from CPZ sends `"turbo": false` and explicit
   `"target_gate": true`; the wizard shows "Turbo OFF / Target gate ON" on the confirm page. If the
   operator turns Turbo on, require a long-confirm dialog explaining auto-approval.
2. **Approvals**: list shows risk score/level and truncated command target; detail shows full JSON,
   agent, task, rule/model reason. Default focus is **Deny**; Allow requires a second confirm tap
   or `a` then `Enter`. `allow_egress` is a separate toggle shown before Allow, with the sandbox note.
3. **Destructive actions**: delete task/finding, revoke pin, stop task, delete scope → confirm dialog
   naming the object; never a single keypress.
4. **Secrets**: never render `Authorization`/`Cookie`/`Set-Cookie` values from traffic (mask header
   values), never log token/password; token file 0600; logout calls `/api/auth/logout` then clears
   token; failed login does not overwrite saved token.
5. **Authorization**: field tools (monitor mode, injection-adjacent scans) require the user's
   existing engagement authorization acknowledgement (ThreatMatrix pattern) and only operate on the
   adapter/interface chosen; built-in scan tools never auto-run at boot.
6. **Network**: CPZ connects over Tailscale only (URL defaults to the tailnet IP); https supported;
   TLS verification on by default.

## 8. Server-side configuration (executed in Plan 0)

- Checkout `/data/artex` (v0.7.2), `.env` with generated `POSTGRES_PASSWORD`, `ARTEX_RUNNER_TOKEN`,
  `ARTEX_BIND_ADDR=100.105.91.3`, `ARTEX_VERSION=0.7.2`, `ARTEX_LLM_PRIVATE_ENDPOINTS=100.111.188.117:11435`.
- `sudo ufw allow in on tailscale0 to any port 8787 proto tcp`.
- Build/pull images; `docker compose up -d`; confirm `/api/health`, `/api/ready`, web UI reachable.
- Setup password (`/api/auth/init` via setup token); login token for scripts.
- Save the 7 Mac LLM profiles (RESEARCH §3 table); run `POST /api/llm/test` per profile; select
  default; set `workers=1`, `traffic_capture=true`, `agent_traffic_binding=true`, `llm_record=true`.
- Smoke task against a LAN HTTP target (Mac `192.168.4.34:8088`, temporary) with scope; verify
  approval flow, activity, LLM records. Note: ARTEX sandbox egress always denies Tailscale
  `100.64.0.0/10` regardless of scope, so workers cannot reach 100.x addresses.
- Optionally build `artex-mcp-rea` later; verify `GET /api/skills` includes `rea`.

## 9. Field mode design (Phase 2)

Local tools (reuse ThreatMatrix implementations/patterns; hardware-gated):
- **Wi-Fi Scan** (`wlan0` preferred for scanning; `iw dev <if> scan` or existing `wifi_scan` parser):
  SSID/BSSID/channel/RSSI/security → local CSV + asset candidates.
- **Monitor + Packet capture** (USB adapter `wlan1` Realtek, never `wlan0` uplink): `radio-ctl`
  equivalent wrapper (`iw dev ... set type monitor`, channel hop, `tcpdump -nn -l -e -i wlan1 -w
  capture.pcap`); parse live counts/types; stop restores managed mode.
- **Probe Sniffer / Packet Monitor** (ThreatMatrix `probe_sniffer_screen`, `packet_monitor_screen`
  parsers) writing CSV/pcap to `captures/wifi/`.
- **BLE Scan** (`btmgmt`/Bluetooth AD parser) → CSV.
- **nmap Host/Port** (`nmap -oX` / `nmap_hosts` parser) → CSV/XML.
- **HTTP fetch** (`curl`) → traffic exchange JSON candidate.

Sync into ARTEX (existing APIs):
1. **Assets/scope**: `POST /api/assets {task_id, assets}` from scan results (subdomain/ip/service
   shapes) and `POST /api/tasks/{id}/scope {kind,value,reason}` for discovered hosts (operator confirms).
2. **Traffic ingest**: HTTP exchanges from local fetches → `POST /api/traffic/ingest {exchanges}`.
3. **Capture attachment**: pcap/CSV upload via chunked upload (`target:"chat"`, `scope:"task"`,
   `id:<taskId>`, `filename`, `totalSize`, `chunkSize`, `sha256`), then `POST /api/chat?task=<id>`
   with the returned `attachment` and a message asking the main agent to analyze the file and record
   findings. Answer and tool steps appear in the CPZ activity screen.
4. **Offline queue**: captures stored under `captures/`; sync screen lists pending items with size;
   uploads retry; local cleanup after success (explicit).

Storage budgets: pcap capped (e.g. 64 MiB rotate), prune captures older than N days (setting), never
fill the device disk; show free space before capture.

## 10. Testing and verification

- **Host unit tests** (no LVGL needed where possible): JSON DTO parsing from captured ARTEX fixtures;
  SSE line/event parser; URL/query building; settings round-trip/permissions; state reducers; API
  client against an in-process POSIX mock server (login 200/401, tasks list, create payload assertion
  `turbo:false`/`target_gate:true`, pending list, decide body, 401 → auth-expired event, timeout,
  response cap, SSE replay + reconnect with `Last-Event-ID`).
- **Simulator**: SDL build on host; scripted screenshot harness (`ARTEX_POCKET_SCREENSHOT=1`,
  `ARTEX_POCKET_VIEW=<name>`) writing exact 320×170 PNGs with fake/recorded data; Xvfb runs; visual
  inspection of every screen for overflow/truncation.
- **Cross build**: `cpz-cmake --preset cp0-cross` + `cp0-cross-deb`; `readelf -h` AArch64; `ldd` all
  needed libs present in BSP/device (`libcurl.so.4`).
- **Device**: install `.deb` on FogoPuter, APPLaunch shows icon and launches, keyboard/Esc/long-Esc,
  connect to sleeper ARTEX, live task + SSE + approval + finding + report flows; framebuffer capture
  matches simulator; memory RSS during use below ~80 MB.
- **Phase 2 hardware**: real Wi-Fi scan on `wlan0`; USB adapter monitor mode + capture on `wlan1`;
  BLE scan; nmap; upload/sync to ARTEX; restore managed mode on exit.
- **Store prep**: `app-builder.json`, icon 256×256, four 320×170 screenshots, PUBLISH.md filled;
  `prepublish_check.py`; **no `cpz-publish` without an explicit ask**.

## 11. Out of scope / deferred

- In-app editing of intercept rules/proxy rewrite hooks/notify channels/chat bridges/agents prompts
  (view or manage from the web UI; CPZ shows listings and approval actions).
- Shared browser live view/take-over, Ghidra sidecar UI, JEPA/dreamer controls (status only).
- Running ARTEX server components on the CPZ.
- REA MCP container wiring (documented optional follow-up; ARTEX already ships the skill).
- Android/other clients.
