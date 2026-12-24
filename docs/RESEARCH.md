# ARTEX Pocket — Research

Evidence gathered 2026-12-23 on the sleeper (`omarchy`, Tailscale `100.105.91.3`).
Source clone: `/home/forest/tmp/artex-inspect` (BaaRai/ARTEX `main`, shallow, 2026-12-23).
Release artifact: `/home/forest/tmp/artex-release/artex-0.7.2-linux-arm64.zip`.
Anything not directly observed is marked **[INFERENCE]**.

---

## 1. What ARTEX is (v0.7.2, AGPL-3.0)

Self-hosted autonomous pentest platform: a Go server (~270 REST routes) with the Next.js UI embedded
via `go:embed`, PostgreSQL 16, a runner that spawns Docker-sandboxed Kali workers + an egress proxy,
and a recording MITM proxy. Agents loop: goals → planner → intents → workers run real tools → facts /
assets / findings written back into a dual graph (asset graph shared per company, exploration graph
per task) → `prove_goal` closes goals with evidence. 2,394 tracked files: 1,646 Go, 160 TSX, 132 TS,
57 SQL, 44 Python, 89 MJS, 30 shell.

Key features (README + `docs/ARCHITECTURE.md`):
- Dual graph + anchors, coverage ledger/coverage mode (Active-SLAM frontier).
- Evidence: recording MITM proxy (:8788, generated CA), browser extension → `POST /api/traffic/ingest`,
  finding↔traffic bindings with verbatim quote verification, replay, HAR import/export.
- Control: intercept approval gate (rules by string/regex/argv prefix, risk score), target gate +
  address pinning at dial time, turbo mode, task/intent token+turn budgets, noise governor,
  untrusted-output nonce framing.
- Findings workflow: severity/status/report state, retest agent, deepen, lineage, exports
  (Markdown single/zip, CSV, JSON).
- LLM profiles: Anthropic, OpenAI, OpenAI-compatible, Ollama, Bedrock gateway; per-profile
  base URL, API key, context window K, thinking type, reasoning effort, streaming, rate limits,
  retry overrides, pool failover/rotation. `ARTEX_LLM_PRIVATE_ENDPOINTS` is an exact `host:port`
  allowlist required for loopback/private model endpoints (`server/server_mgmt.go:2559`).
- System: agents/prompts, MCP servers (stdio in task container via `ARTEX_MCP_PROFILES_FILE`, or
  HTTP/SSE), skills (`skills/` dir, 18 shipped incl. `rea`), custom tools, notifications (email,
  webhook, Telegram, Slack, Teams, Feishu, DingTalk, WeCom), chat bridge, web search, audit logs,
  task categories/templates/archives, companies/assets, ScopeSentry sync, Ghidra sidecar,
  shared browser, JEPA/dreamer experiments.
- `docs/local-models.md`: self-hosted models need traffic_capture ON, agent_traffic_binding ON,
  context_window_k set below the served window, and enough parallel server slots (≈ workers + 3).

### Release artifact (REA)

REA CLI 6.9.0 (`~/.local/share/mise/installs/node/26.14.0/bin/rea`) was used to inspect the shipped
artifact, as requested.

| Check | Evidence ID | Result |
| --- | --- | --- |
| `rea inspect-go-binary` on `artex-0.7.2-linux-arm64/artex` | `ev_f9ad5266029fb1ee65dc0526cff7ba57e6f91ff603eba0753db4c2b6937287b1` | ARM64 ELF, 54,329,470 B, sha256 `5c563fb052ff76d260b62d0a0bec2ea7de6b157c5730a4f0349cdbdfe3df84c3`; Go 1.26.11; module `github.com/Autumn-27/artex/cmd/artex` @ v0.7.2; `github.com/Autumn-27/norma` v0.4.11 replaced by `github.com/BaaRai/Norma` v0.4.14; statically linked, stripped |
| `rea inspect-binary-hardening` | `ev_296d7f64947827ad2f60564a823a87c50cc1df74914469b43569f21154080f91` | ELF hardening observations for the same image |
| `rea inspect-artifact` on the release zip | `ev_b4781e6a5e96d1b92b9c4fb8ade0b6644a666f6856156418e6fe21adeb2a8d78` | zip sha256 `96823b5e69f5e018669df096e53268e4a345d31eb8a6e17d5590737fd2a2ae21`; inventory includes binary, 18 skills, 6 wordlists, `start.sh`, `README.md` |
| `rea inspect-go-binary --include-string-literals` | bundle saved `/home/forest/tmp/rea-go-strings.json` | bounded inferred Go UTF-8 string literals recovered |

`rea analyze` (Ghidra provider) failed with `provider_unavailable` — Ghidra needs `JAVA_HOME`
configured; not needed here because ARTEX source is public (REA skill: use normal repo tools for a
complete source repository). No decompilation claims are made.

REA conclusion: the shipped binary matches the v0.7.2 source tree (build metadata, skills payload);
it is not usable on the CPZ as a full server (needs PostgreSQL + Docker sandbox; CPZ has 512 MB RAM).

---

## 2. API surface the CPZ app uses

Auth: `GET /api/auth/status` → `{initialized}`; `POST /api/auth/init {password, setup_token}` and
`POST /api/auth/login {username, password}` → `{"token": "<jwt>"}`; every API request carries
`Authorization: Bearer <token>` (`extractToken` in `server/auth.go:731` accepts only the Bearer
header). JWT TTL 7 days, revocable session rows; `POST /api/auth/logout`. Password 12–72 bytes.
`GET /api/health` and `/api/ready` are public.

SSE: `GET /api/exploration/activity/stream?task=<id>&since=<cursor>` → `Content-Type:
text/event-stream`, starts with `: ok\n\n`, then `id: <n>\ndata: <activity JSON>\n\n`; replay from
`since`, live tail after; `Last-Event-ID` honored. Task-scoped; `?intent=<id>` filters one worker.
Other SSE: `/api/logs/stream`, `/api/traffic/stream` (WS/SSE messages), `/api/side-questions/{id}/events`.

### Feature → endpoint map (from `web/src/lib/api.ts` + Go handlers)

| Area | Endpoints (method path) | Key request/response facts |
| --- | --- | --- |
| Health/stats | `GET /api/health`, `/api/ready`, `/api/stats`, `/api/me` | health: `{ok, service, version, build{...}, isolation{mode,reason}}` |
| Tasks list/detail | `GET /api/tasks[?company=]`, `GET /api/tasks/{id}` | list `{tasks: Task[], active: "id"}`; Task has `id,name,description,goal,status,created_at,completed_at,last_activity_unix,paused,queued,active,in_flight,findings{critical,high,medium,low},stalled,goals_total,goals_met,engine_mode,tokens,llm_profile_id(s),llm_rotate,active_llm_profile_id,llm_failover_state,coverage_enabled,task_mode,target_gate,turbo,planning{state,reason,next_check_at}` |
| Create task | `POST /api/tasks` | body: `name, description, goal, llm_profile_ids[], llm_rotate, source_task_ids[], company_ids[], timeout_seconds, seed_first_intent, plan_heartbeat_seconds, coverage_enabled, task_mode, coverage_profile, intercept_rules[], credentials[], target_gate*, turbo*`. **`turbo` omitted/null/true ⇒ ON** (`req.Turbo == nil \|\| *req.Turbo`); **`target_gate` omitted defaults ON only for scoped tasks**. Always send `"turbo": false` unless the operator explicitly enables it. |
| Task control | `POST /api/tasks/{id}/control {action: pause\|resume\|resume_planning}`, `POST /api/tasks/{id}/extend {seconds}`, `POST /api/tasks/{id}/retarget {old_host,new_base_url}`, `PATCH /api/tasks/{id} {name,target_gate,turbo,pinned}`, `PUT /api/tasks/{id}/llm {llm_profile_ids, active_llm_profile_id, llm_rotate}`, `DELETE /api/tasks/{id}` | delete takes `{delete_assets,delete_traffic,delete_files,delete_findings}` |
| Goals/intents | `GET/POST /api/tasks/{id}/goals`, `PATCH/DELETE .../goals/{gid}`, `GET /api/exploration/intents[?task=]`, `POST /api/tasks/{id}/intents/{iid}/control {action,reason,mode}`, `.../rerun`, `.../rerun-blocked`, `.../messages {message,request_id}` | goals `{goals: TaskGoal[]}`; intent control pause/resume/cancel |
| Task scope/egress | `GET /api/tasks/{id}/scope` → `{scope, egress}`, `POST /api/tasks/{id}/scope {kind,value,reason}`, `DELETE .../scope/{sid}`, `GET /api/tasks/{id}/egress`, `GET /api/tasks/{id}/coverage`, `.../coverage-graph`, `.../coverage/frontier`, `POST .../coverage/waive` | scope kinds company/root_domain/subdomain/ip/cidr |
| Target pins | `GET /api/tasks/{id}/target-pins`, `POST .../target-pins/{pid}/revoke`, `GET /api/target-gate/posture`, `GET /api/target-gate/exemptions` | applied to approvals |
| Activity | `GET /api/exploration/activity?task=&intent=&since=&limit=` → `{items, cursor}`, `GET .../activity/{seq}`, `.../activity/history?task=&session=main\|plan\|intent:N&before=&limit=` → `{items,snapshot_cursor,earliest_cursor,has_more}`, SSE `.../activity/stream` | activity DTO carries id/kind/session/text/detail etc. |
| Approvals | `GET /api/intercept/pending` → `{pending: [...]}`, `GET /api/intercept/pending/{id}`, `POST .../decide {decision: allowed\|denied, allow_egress}`, `POST /api/intercept/pending/batch-decide {ids[], decision, allow_egress}` → `{decided, failed, results[]}`, `POST .../always-allow` (creates argv allow rule; request stays pending), `GET /api/intercept/history`, `GET /api/intercept/rules`, `POST/PUT/DELETE /api/intercept/rules[/{id}]`, `/toggle`, `/api/asset-intercept/rules`, task rules `/api/tasks/{id}/intercept-rules` | InterceptPending: `{id, task_id, agent_name, tool_name, tool_input, status, reason, risk{score,level,reasons}, decision_source, decided_by, created_at}`; sandbox note: target-gate approval does **not** grant egress; pass `allow_egress:true` to also write scope/pins or add scope separately (`POST /api/tasks/{id}/scope`) |
| Findings | `GET /api/exploration/findings` (bare array if no task and no page/limit; `{items,total,page,page_size}` with `page`/`limit`; with `task=` → task nodes array), filters `severity,status,report_state,verification_status,vulnclass,q,sort,task_id,company,asset_scope`; `GET .../findings/{id}?context_task=`, `PATCH ... {name,vulnclass,severity,status,report_state}`, `DELETE`, `GET .../findings/{id}/traffic`, `POST .../traffic {traffic_refs}`, `PATCH/DELETE .../traffic/{binding}`, `GET .../traffic/{binding}`, `.../body?side=request\|response&offset=`, `GET .../lineage`, `GET/POST .../retests`, `POST .../deepen {description}`, `/stats`, `/groups`, `/asset-tree`, `/export?format=md-single\|md-zip\|csv\|json&scope=filtered\|all\|selected[&ids=]` | Finding: `{id, finding_id, vulnclass, name, severity, status, report_state, summary, evidence, report, poe_level, verification_status, verification_note, counterevidence, confidence_rationale, assets[], task_id, ts, traffic_count}` |
| Traffic | `GET /api/traffic?page=&size=&host=&method=&q=&status=&...`, `GET /api/traffic/exchange?id=`, `GET /api/traffic/blob?hash=`, `GET /api/traffic/stream?exchange=&offset=&limit=`, `POST /api/traffic/replay`, `GET /api/traffic/export/har`, `POST /api/traffic/import/har`, `GET /api/traffic/hosts`, `/hooks`, `/rewrite-rules`, `GET /api/traffic/retention/run` (POST) | replay errors 413/502/503/504 |
| Chat | `POST /api/chat?task=<id> {message, attachments?, seg?}` → 202 `{status:"accepted", mode:"llm"}` or 200 rule reply; `GET /api/tasks/{id}/chat/status` → `{running}`; `POST /api/tasks/{id}/chat/stop`; `GET /api/exploration/main-sessions?task=`, `POST /api/exploration/main-session/new?task=`; steps/answer stream as activity | chat continues while task paused |
| Uploads | `POST /api/chat/upload?scope=task\|session\|staging&id=`, `POST /api/workspace/upload?path=`, `POST /api/uploads/init {target: chat\|workspace, scope, id, path, filename, totalSize, chunkSize, sha256}` → `{uploadId,chunkSize,totalChunks,maxConcurrency}`; `PUT /api/uploads/{id}/chunks/{index}` raw chunk → `{index,size,sha256}`; `POST /api/uploads/{id}/complete` | max 512 MiB combined; workspace complete → `{uploaded:1,name,path,size,sha256}`; chat complete → `{attachment:{name,path,size,abs},sha256}` |
| Report | `GET /api/report?task=<id>` (text/markdown) | save/display on CPZ |
| LLM config | `GET /api/llm/profiles` → `{profiles}`, `POST /api/llm/profiles` (save/create), `/active {id}`, `/reload`, `GET /api/llm/pool` → `{enabled,bind_fallback,chain}`, `POST /api/llm/pool/reset {id}`, `POST /api/llm/models {provider,base_url,api_key,proxy}`, `POST /api/llm/test {...}` → `{ok,error,latency_ms,model,reply}`, `GET /api/llm/records`, `/records/by-model`, `/llm/retry-policy` | profile fields: `name, format: openai\|anthropic\|openai-responses\|ollama\|bedrock-gateway, model, base_url, api_key, context_window_k, thinking_type(""\|disabled\|enabled), reasoning_effort(""\|low..max), streaming, max_tokens, max_tokens_field, request_timeout_seconds, rate_per_second, rate_per_minute, priority, pool_exclude, extra_body, retry` |
| Settings | `GET /api/settings`, `PUT /api/settings` (partial patch), `/settings/noise`, `/settings/dnslog`, `/settings/ssrf-verification` | `workers` (default 3), `traffic_capture`, `agent_traffic_binding`, `llm_pool_enabled`, `llm_pool_bind_fallback`, `task_concurrency_enabled/limit`, `noise_profile`, `traffic_retention_days` |
| System | `GET /api/agents`, `/agents/{key}`, `/skills`, `/skills/{name}`, `/mcp`, `/mcp/{id}/tools`, `/logs`, `/logs/history`, `/logs/stream`, `/audit`, `/commands`, `/task-categories`, `/task-templates`, `/task-archives`, `/companies`, `/assets`, `/assets/counts`, `/stats`, `/tokens/*`, `/exploration/findings/export` | read-only listing on CPZ where editing is risky |
| Traffic ingest (field sync) | `POST /api/traffic/ingest {exchanges:[{method,url,status,requestHeaders,requestBody,responseHeaders,responseBody}]}` | `ExternalExchange` tags exact; 32 MiB body cap, body truncation, max batch; response `{ingested,failed}` |
| Assets (field sync) | `POST /api/assets {task_id, assets:[{type, ...}]}` | types root_domain/subdomain/ip/app/service http/service other/endpoint; `open_ports` = `{port,service}`; service with `url` → HTTP service, without → other service; response `{results,errors}` |

`GET /api/tasks/{id}/llm/resolution` and `/api/tasks/{id}/outcome` exist for diagnostics.
Web UI page set (for parity tracking): dashboard, chat, function/{assets,browser,commands,findings,
llm-records,sync,tasks,traffic,workspace}, system/{agents,chat-bridge,intercept,llm,logs,mcp,notify,
settings,skills,tools}.

---

## 3. Deployment facts on the sleeper (host for ARTEX)

- Tailscale IP `100.105.91.3`; Docker active (API needs `sudo`); root disk 77 GB free, `/data` 753 GB free.
- UFW active; currently no rule for 8787 — `sudo ufw allow in on tailscale0 to any port 8787 proto tcp`
  is required (only tailnet source allowed; never expose beyond tailnet).
- Compose (`docker-compose.yml`): `postgres:16-alpine`, `artex` (build; `ARTEX_BIND_ADDR:-127.0.0.1`:8787),
  `artex-runner` (mounts docker.sock, spawns `artex-worker`/`artex-egress-proxy`), `ARTEX_SANDBOX=required`
  default. Required env: `POSTGRES_PASSWORD`, `ARTEX_RUNNER_TOKEN`; also set `ARTEX_BIND_ADDR=100.105.91.3`,
  `ARTEX_LLM_PRIVATE_ENDPOINTS=100.111.188.117:11435`, `ARTEX_VERSION=0.7.2`.
- Data volumes are relative to the compose directory (`./data`); use `/data/artex` as the checkout root
  so task workspaces/egress audit/Postgres volume live on the 1.8 TB disk.
- **Sandbox egress denies `100.64.0.0/10` (all Tailscale IPs) regardless of scope** (`docs/SANDBOX.md`
  40–50; `sandbox/policy.go:28`); loopback, link-local, metadata, and Docker bridge subnets are also
  never reachable. Worker targets must be LAN (e.g. `192.168.4.x`, reachable when scoped) or public
  authorized hosts. Panel traffic (CPZ→ARTEX API, ARTEX→Mac LLM) is not sandbox egress and works over
  Tailscale. Smoke target therefore uses the Mac's LAN IP `192.168.4.34:8088`.
- Build: `docker compose build artex artex-runner` and
  `docker compose --profile build-only build artex-worker artex-egress-proxy` (plain `up --build` does
  not build the per-task images; first task fails otherwise — README #900).
- First setup: setup token in `docker compose logs artex | grep "Setup token"`; `/setup` or
  `POST /api/auth/init {password, setup_token}` (password 12–72 bytes).
- Loading/CPU warning: worker image is Kali-sized; build and task execution compete with omp on 6 cores /
  16 GiB (currently ~5.5 GiB available). Start ARTEX `workers` at 1 and one task at a time; measure.

### Mac Mini M6 llama-swap (LLM backend)

From `skill://mac-mini-model-operations` (verified 2026-12-21) and checked live today:
- Endpoint `http://100.111.188.117:11435/v1`, llama-swap behind Qwen4Server; Bearer token on every
  request; key file `$HOME/Library/Application Support/com.forest/llm-api-key` exists on the Mac
  (mode 600, 43 bytes). Key never printed; retrieve over SSH only into a variable/file pipe.
- llama-swap `globalConcurrencyLimit: 4`, llama-server `-np 1`; routing is the **matrix** engine:
  `qwenpair = (qwen4|qwen4-uncensored) & nomic-embed-text` (Qwen4 runs alone; evicts helper);
  `bigs = (ornith-1.5|qwen3.8-27b|gemma-4-26b|cyber-tiel-35b) & (qwen3.5-4b|nomic-embed-text)`.
  Requesting a model outside the running set evicts it (cold reload ~10–25 s).
- Production constraints (do not change without explicit user request): Qwen4 pair at **131072 ctx,
  q8_0 KV, MTP depth 1**; ornith-1.5 196608; qwen3.8-27b 262144; gemma-4-26b 262144 MTP d1 -ub 256;
  cyber-tiel-35b 262144 MTP d1 -ub 256; qwen3.5-4b 16384 text-only helper; nomic-embed-text.
- Reasoning contracts: Qwen4 pair accepts only `reasoning_effort` low|high|xhigh; thinking-off uses
  `chat_template_kwargs.enable_thinking=false` (top-level `enable_thinking` is ignored). Qwen3.8-27B
  accepts low|medium|xhigh. Ornith, Gemma, CyberTiel, Qwen3.5 have only the enable_thinking toggle.
- **Concurrency implication [INFERENCE from skill facts + llama-swap config]**: ARTEX expects
  ~workers + 3 simultaneous model calls. llama-swap allows 4 concurrent but `-np 1` means calls to the
  same model queue inside llama-server; long queues can hit request timeouts. Start with ARTEX
  `workers=1`, generous `request_timeout_seconds`, and one task; measure real queueing. Do not run
  different big models for planner/worker simultaneously (matrix eviction causes repeated 10–25 s
  reloads); use one model per task and configure other profiles only for explicit failover/rotation.
- `ARTEX_LLM_PRIVATE_ENDPOINTS` must include exact `100.111.188.117:11435` or ARTEX refuses the
  private/CGNAT model URL.

Proposed ARTEX profiles (all format `openai`, base URL `http://100.111.188.117:11435/v1`, same bearer):

| Profile name | model | context_window_k | reasoning/thinking | notes |
| --- | --- | ---: | --- | --- |
| `mac-qwen4-uncensored` | `qwen4-uncensored` | 120 | `reasoning_effort=low` (or high profile) | alternate default; runs alone; ~53 tok/s |
| `mac-qwen4` | `qwen4` | 120 | `reasoning_effort=low` | same family |
| `mac-ornith-1.5` | `ornith-1.5` | 180 | blank (toggle-only) | fast agentic; coexists with bigs |
| `mac-qwen3.8-27b` | `qwen3.8-27b` | 240 | `reasoning_effort=low` | slow dense; best tools |
| `mac-gemma-4-26b` | `gemma-4-26b` | 240 | blank | fast general; weak multi-turn |
| `mac-cyber-tiel-35b` | `cyber-tiel-35b` | 240 | blank | **proposed default**; offensive/CTF tuned; 262k ctx |
| `mac-qwen3.5-4b` | `qwen3.5-4b` | 14 | blank | helper; `pool_exclude: true` (evicts/evicted by bigs) |

Set `traffic_capture: true`, `agent_traffic_binding: true`. Set `llm_record: true` during bring-up to
verify responses in `/api/llm/records`. Do not enable `llm_pool_enabled` until measured; use explicit
per-task profile chains with `llm_rotate:false` for failover.
**Verify in Phase 0**: the exact reasoning/thinking fields ARTEX sends against llama-swap (a 400 for
an unsupported field is the likely first failure — `POST /api/llm/test` returns the server error text).
`extra_body` is documented for OpenAI Responses only; if Qwen4 needs `enable_thinking=false`, prefer
leaving thinking default-on with a valid effort rather than relying on unsupported fields.

---

## 4. CPZ constraints and assets

- SoC RP3A0/BCM2837, quad Cortex-A53 1 GHz, **512 MB RAM (~350 MB usable; >120 MB RSS risks swap/OOM)**,
  320×170 ST7789v3 framebuffer, TCA8418 keyboard, ES8389 audio, Wi-Fi 802.11b/g/n (`wlan0`),
  BT 4.2 (`hci0`), battery. Never hard-code `/dev/fb0`: resolve from `/proc/fb` (`panel-mipi-dbid` on
  this unit), stop the user unit `APPLaunch.service` before manual visual tests.
- USB host: Realtek 8812AU/8821AU `0bda:0811` dual-band adapter (`wlan1`, `phy1`) per ThreatMatrix
  handover — monitor mode + injection; uplink `wlan0` must never enter monitor mode.
- ThreatMatrix provides working patterns (MIT): `ProcessRunner` (child process, sudo -n, no LVGL off
  the UI thread), `linux_input` keyboard routing (short Esc back / long Esc quit), `settings_store`,
  `loot` capture paths, `wifi_monitor` (iw phy parsing, hop plans), `tcpdump` packet/probe parsing,
  BLE scan, nmap host parsing, i18n, screenshot service, `desktop_virtual_keypad`, tests harness.
  Reference app layout: `~/Work/projects/threatmatrix` (and `absorb-zero` for headless screenshot
  harness + `scripts/run-tests.sh`).
- BSP sysroot `~/.local/share/cpz/sdk`: `curl/curl.h` + `libcurl.so.4` (8.14.1) present; `libssl`,
  `libcrypto`, `libsqlite3`, `libjansson` present; **no `cJSON.h` in BSP** (host has cJSON 1.7.19).
  Plan: vendor cJSON 1.7.19 (MIT, two files) under `third_party/cjson/`; link system/BSP libcurl
  (`find_package` for desktop via pkg-config, `cm0_find_library(CURL_LIBRARY curl libcurl.so libcurl.so.4)`
  for CP0). Verify `ldd` on the cross binary against the BSP and device (`libcurl.so.4` must be in the
  device image; `curl` binary is present per ThreatMatrix catalog).
- Device `fogoputer` (`100.89.232.19`) was **offline** at planning time (last seen 29 m); SSH
  `fogo@Fogoputer` timed out. Resolve by MAC `f0:40:af:90:71:42`; power on before device work.
- Device has Tailscale (ThreatMatrix handover used `ssh fogo@FogoPuter` and `100.89.232.19`).

## 5. Licensing

- ARTEX is **AGPL-3.0**. This project is a separate client over HTTP; no ARTEX code is copied in
  Phase 1. To avoid any question and to match upstream philosophy, license the project AGPL-3.0-only.
  If field mode ports any ARTEX Go/agent code, AGPL applies fully.
- ThreatMatrix is MIT (Forest's project); reusing its patterns/files in an AGPL-3.0 project is
  compatible; keep attribution in `NOTICE`/file headers.
- ARTEX brand/logo belongs to upstream; do not reuse the logo without need; app icon should be a
  distinct functional symbol (radar/terminal/shield motif).

## 6. Open risks / unknowns

1. **llama-swap concurrency**: ARTEX calls (planner + workers + main + judge) exceed `-np 1`; measure
   with workers=1 and long timeouts; may need serial task settings, not Mac config changes.
2. **Reasoning/thinking field mismatch**: ARTEX profile `thinking_type`/`reasoning_effort` vs
   llama-swap template contract; verify with `POST /api/llm/test` in Phase 0.
3. **Model swapping**: multi-profile rotation across big models causes evictions/reloads; keep one
   model per task.
4. **Sleeper resources**: 16 GiB RAM with ~5.5 GiB free and 6 cores; Docker worker image build can
   take time/disk; avoid running heavy ARTEX tasks while omp is busy.
5. **CPZ libcurl runtime**: confirm device has `libcurl.so.4` compatible with BSP 8.14.1 headers
   (soname matches; ABI should be stable); fallback: spawn `curl` via ProcessRunner if linking fails.
6. **CPZ memory**: JSON parsing of large responses (traffic bodies, reports, activity) must be capped
   and spilled; never load unbounded bodies.
7. **Approve-on-CPZ safety**: approving commands from a tiny screen; require detail view + explicit
   confirm; default `turbo:false`; never auto-approve; display risk score and full argv.
8. **Field mode sync of findings**: no REST endpoint exists for manual finding creation (only agent
   tools). Sync path is captures/assets/scope/traffic + chat instruction to the task's main agent to
   analyze and record findings; verify in Phase 2 (alternatively extend upstream, which forks ARTEX —
   avoid).
9. **Device offline**: hardware verification gates wait on FogoPuter being reachable.
