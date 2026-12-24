# ARTEX Pocket — Build Handover

**Fresh chat starts at** [`docs/superpowers/plans/2026-12-23-artex-pocket-final.md`](superpowers/plans/2026-12-23-artex-pocket-final.md).
That plan is the remaining work. The sections below are historical. Do not treat "no code written" as current.

# ARTEX Pocket — Build Handover (historical)

Updated 2026-12-23. **Planning phase complete. No code written. Nothing deployed to the sleeper or
the CPZ. No git commits.**

## What is being built

A Cardputer Zero app (`artex-pocket`, LVGL 9.5, 320×170) that gives full operator access to a real
ARTEX v0.7.2 server (tasks, live activity, approval gate, findings/evidence, traffic, chat, reports,
LLM/system views) running on the sleeper, with all LLM inference on the Mac Mini M6 llama-swap.
Phase 2 adds CPZ onboard hardware field tools (onboard Wi-Fi scan, USB Realtek monitor-mode
probe/packet sniffer, Bluetooth, nmap) and capture sync into ARTEX tasks.

User decisions already locked (2026-12-23):
- Hybrid: Phase 1 console against sleeper ARTEX; Phase 2 on-device field mode syncing into it.
- REA: inspect ARTEX's shipped artifact now (done — evidence in `docs/RESEARCH.md` §1).
- Models: configure all 7 compatible Mac M6 models as ARTEX LLM profiles (failover/rotation;
  task chooses). No models on the CPZ.
- Scope: console + local hardware tools + Store packaging prep (never publish without explicit ask).
- "Full featured access from CPZ using its onboard hardware in testing: all caps, builtin Wi-Fi and
  the USB Wi-Fi packet sniffer."

## Read in this order

1. [`RESEARCH.md`](RESEARCH.md) — ARTEX architecture, exact API map, REA evidence, Mac LLM constraints,
   sleeper/CPZ facts, licensing, risks.
2. [`superpowers/specs/2026-12-23-artex-pocket-design.md`](superpowers/specs/2026-12-23-artex-pocket-design.md)
   — full design: decisions, screens, client modules, API contracts, safety invariants, field mode,
   testing, out-of-scope.
3. Plans (execute in order):
   - [`superpowers/plans/2026-12-23-artex-server-bootstrap.md`](superpowers/plans/2026-12-23-artex-server-bootstrap.md) (Plan 0)
   - [`superpowers/plans/2026-12-23-artex-pocket-console.md`](superpowers/plans/2026-12-23-artex-pocket-console.md) (Plan 1)
   - [`superpowers/plans/2026-12-23-artex-pocket-field.md`](superpowers/plans/2026-12-23-artex-pocket-field.md) (Plan 2)

## Current state (verified today)

- ARTEX source cloned at `/home/forest/tmp/artex-inspect` (BaaRai/ARTEX main); release zip
  `/home/forest/tmp/artex-release/artex-0.7.2-linux-arm64.zip` (sha256 `96823b5e…`), extracted binary
  sha256 `5c563fb0…`. REA evidence ids: go build `ev_f9ad52…`, hardening `ev_296d7f…`, artifact
  inventory `ev_b4781e…`; string-literal bundle `/home/forest/tmp/rea-go-strings.json`.
- Sleeper (`omarchy`, Tailscale `100.105.91.3`): Docker active (needs `sudo`), `/data` 753 GB free,
  root 77 GB free, ~5.5 GiB RAM available, UFW active (no 8787 rule yet). **ARTEX not deployed yet.**
- Mac Mini M6 (`100.111.188.117`, `ssh jakes-mac-mini`): llama-swap reachable at
  `http://100.111.188.117:11435/v1` (401 without bearer); key file present (43 B, mode 600).
- CPZ `fogoputer` (`100.89.232.19`): **offline** at planning time (last seen ~29 min before); SSH
  `fogo@Fogoputer` timed out. Resolve by MAC `f0:40:af:90:71:42`; power on before device work.
- Project dir `/home/forest/Work/projects/artex-pocket/` contains only docs (this package).

## Fresh-chat first actions

1. Read the three docs above (RESEARCH → spec → current plan).
2. Run `cpz-doctor` (host toolchain) and check device/tailnet status:
   `tailscale status | grep -E 'fogoputer|macmini|omarchy'`, `ssh fogo@Fogoputer 'cat /proc/fb'`.
3. Execute Plan 0 (server bootstrap) first: clone ARTEX to `/data/artex`, `.env` (mode 600), UFW
   rule on `tailscale0` port 8787, build 4 images, setup password, create/test all 7 LLM profiles,
   settings `workers=1` + capture/binding/llm_record, smoke task with explicit `turbo:false` /
   `target_gate:true` and approval flow. **Do not pass to Plan 1 until Phase 0 exit gate passes.**
4. Execute Plan 1 (scaffold → API/SSE → screens → package → device live verification).
5. Execute Plan 2 only after Phase 1 is live-verified; verify hardware on FogoPuter.

## Critical gotchas (do not rediscover the hard way)

- **ARTEX `turbo` defaults ON when omitted** (`req.Turbo == nil || *req.Turbo`). The CPZ app and all
  scripts must send `"turbo": false` explicitly unless the operator turns it on. Send explicit
  `"target_gate": true` for scoped tasks.
- **Private LLM endpoint**: ARTEX refuses `100.111.188.117:11435` unless
  `ARTEX_LLM_PRIVATE_ENDPOINTS=100.111.188.117:11435` is set in `.env` (restart artex after edit).
- **Mac model constraints** (do not change without explicit user request): Qwen4 pair stays 131072
  ctx / q8_0 KV / MTP d1; matrix routing evicts models outside the running set; llama-server `-np 1`
  queues concurrent calls — start with ARTEX `workers=1`, generous `request_timeout_seconds`, one
  model per task, no cross-model rotation while running.
- **Never print secrets**: Postgres password, runner token, Mac key, ARTEX JWT. Token file
  `/data/artex/.operator-token` 0600; CPZ stores only the JWT (0600), never the password.
- **CPZ**: 512 MB RAM (~350 usable, >120 MB RSS danger); LVGL 320×170; never LVGL from worker
  threads; libcurl + vendored cJSON (BSP has curl headers/libcurl.so.4 but no cJSON header);
  keep `LV_USE_DRAW_SW_ASM_NEON 0`; use `~/.agents/cpz/toolchains/cp0-aarch64-linux-gnu.cmake`
  (`-nostdinc`); `APPLaunch.service` is a **user** unit holding `/dev/fb0` — stop it for manual
  framebuffer tests, restart after; device framebuffer is `panel-mipi-dbid`.
- **Monitor mode only on the USB adapter** (`wlan1` Realtek), never `wlan0` uplink; restore managed
  mode on stop/exit; all offensive/active tools hardware-gated + session authorization ack.
- **Sandbox egress never reaches Tailscale `100.64.0.0/10`** (regardless of scope). Worker targets
  must be LAN/public; the CPZ↔ARTEX API and ARTEX→Mac LLM calls are panel traffic and work over
  Tailscale. Use the Mac LAN IP `192.168.4.34:8088` for the Phase 0 smoke target.
- **Findings sync**: ARTEX has no REST create-finding endpoint; field findings go via workspace
  upload + chat instruction to the task main agent (or traffic ingest for HTTP). Exact upload /
  ingest / asset JSON shapes are already verified in Plan 2 Task 5–6 (re-check if ARTEX is upgraded).
- **Never commit/push/publish** unless Forest explicitly asks; AGPL-3.0-only project; ThreatMatrix
  (MIT) reuse attributed in `NOTICE`.

## Phase gates

| Gate | Definition of done |
| --- | --- |
| Phase 0 | ARTEX health OK over Tailscale; 7 LLM profiles pass `/api/llm/test`; smoke task ran with approval gate + live activity + tokens; `DEPLOY-NOTES.md` written |
| Phase 1 | Host tests pass; all views screenshot exact 320×170; `.deb` installs/launches on FogoPuter; live flows against sleeper ARTEX verified; prepublish_check passes; no publish |
| Phase 2 | Wi-Fi scan, USB monitor/probe/packet capture, BLE, nmap verified on device with evidence; adapter restored; sync to ARTEX verified; memory/disk/cleanup recorded |

## Open questions/risks for the build session

1. ARTEX profile reasoning fields vs llama-swap templates (`POST /api/llm/test` will show exact 400s).
2. llama-swap `-np 1` queueing with planner + worker + main-agent calls; tune ARTEX `workers` and
   timeouts; do not modify Mac production config without Forest.
3. Sleeper RAM/CPU headroom while Docker worker images build/run (omp uses ~10 GiB).
4. Phase 2 upload/ingest/asset JSON shapes are verified in the plan (upload init
   `{uploadId,chunkSize,totalChunks,maxConcurrency}`, workspace complete `{uploaded,name,path,size,sha256}`,
   `ExternalExchange` tags, `open_ports` `{port,service}`); re-check if ARTEX is upgraded past v0.7.2.
5. FogoPuter offline at planning time; device hardware verification pending.

---

## Build session result (2026-12-23, executed)

- **Plan 0 (server): COMPLETE.** ARTEX v0.7.2 live at `/data/artex` on `100.105.91.3:8787`
  (UFW tailscale0 only), 7 Mac M6 LLM profiles all `ok:true` on `/api/llm/test`, settings
  `workers=1` + capture/binding/llm_record, smoke task passed (approval gate + 38 activity events +
  tokens + report; task cleaned up). Notes: `/data/artex/DEPLOY-NOTES.md`. Operator JWT
  `/data/artex/.operator-token` (0600); break-glass admin password `/data/artex/.admin-password`
  (0600, generated in the automated session; never printed).
- **Plan 1 (console): host COMPLETE, device pending.** Greenfield project in
  `/home/forest/Work/projects/artex-pocket` (own folder; docs kept). Desktop + AArch64 builds pass;
  `./scripts/run-tests.sh` = 97/97 tests; 24 views + 4 store screenshots at exact 320x170
  (`./scripts/make-screenshots.sh`, visually inspected; JA render checked); package
  `dist/artex-pocket_0.1.0_rev1_arm64.deb` (sha256 in PUBLISH.md); `prepublish_check.py` passed.
  No publish. FogoPuter was offline all session (`tailscale status` offline; SSH timed out), so
  `.deb` install + live flows on device are NOT done.
- **Plan 2 (field): host COMPLETE, hardware pending.** All field modules + tests delivered (capture
  manifest store, process runner, iw scan/phy/hop/monitor-only USB selection, tcpdump 802.11 parser,
  btmgmt BLE, nmap validation/parse/export, assets/scope/traffic-ingest builders, chunk upload +
  chat). Field UI screens wired (Wi-Fi scan, monitor/capture, probe, BLE, nmap, captures, sync queue,
  push assets+scope). Device hardware verification pending on FogoPuter (offline).
- Evidence: `docs/evidence/2026-12-23/BUILD-NOTES.md`, `FIELD-NOTES.md`.

### Device verification addendum (same day)
FogoPuter came online; Plan 1 live-device and Plan 2 hardware verification were completed:
- `.deb` installed (ALL_LIBS_OK), launcher entry/icon visible, live console verified against sleeper ARTEX
  (dashboard, tasks/detail, SSE activity LIVE, approval detail + live deny, long-Esc exit, RSS ~15 MB).
- Field hardware verified live: wlan0 Wi-Fi scan, USB wlan1 monitor + channel hop + tcpdump pcap/counts
  + restore managed (also on SIGTERM), BLE btmgmt discovery, nmap top100 + CSV, multipart upload + chat
  sync to a task. Probe-sniffer live capture and CPZ traffic ingest remain not live-exercised.
- Device-discovered fixes: multipart upload endpoint (ARTEX v0.7.2 has no chunked upload API),
  tcpdump `dBm` format, ProcessHandle drain/group-kill, activity DTO mapping, findings query path,
  status/footer UI, SIGTERM cleanup. Host tests now 97/97. Evidence: `docs/evidence/2026-12-23/FogoPuter-RESULTS.md`,
  `device-screens/`.
