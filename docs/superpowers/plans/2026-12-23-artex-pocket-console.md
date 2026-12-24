# ARTEX Pocket Console (Phase 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the CPZ-native 320×170 LVGL app `artex-pocket` that logs into sleeper ARTEX (`http://100.105.91.3:8787`) and provides full operator access: tasks, live activity, approvals, findings/evidence, traffic, chat, reports, LLM/system screens, packaged as an APPLaunch `.deb`.

**Architecture:** C++17 + LVGL 9.5 (framebuffer/evdev on device, SDL on host) + libcurl (BSP `libcurl.so.4`, host `libcurl`) + vendored cJSON 1.7.19. One HTTP worker thread and one SSE thread post results to a mutex inbox drained on the LVGL thread by `lv_timer`. State lives in `viewmodel::AppViewModel`; screens are thin builders like ThreatMatrix.

**Tech Stack:** CMake + Ninja Multi-Config presets (`linux-x86-64`, `cp0-cross`), LVGL 9.5, libcurl, cJSON, evdev keyboard, `cpz-cmake`/`cpack`, host test harness.

**Spec:** `docs/superpowers/specs/2026-12-23-artex-pocket-design.md` (§4, §5, §6, §7, §10)

## Global Constraints

- CPZ: 512 MB RAM (~350 usable, stay < 80 MB RSS), 320×170, quad A53; never call LVGL from worker
  threads; never buffer unbounded responses (default cap 1 MiB, report 2 MiB).
- APPLaunch contract: `Terminal=false`, GUI executable, `Icon=share/images/artex-pocket.png`,
  `[Desktop Entry]`, `Type=Application`, install under `/usr/share/APPLaunch/{applications,bin,share/images}`.
- Short `Esc` pops one screen; long `Esc` (≥800 ms) exits cleanly. Return-to-launcher verified.
- Always send `"turbo": false` and explicit `"target_gate": true` in task creation from CPZ unless the
  operator explicitly changes it via a confirm dialog.
- Never store passwords. Token file 0600. Never log token/body secrets. Mask traffic auth headers.
- License AGPL-3.0-only; attribute ThreatMatrix (MIT) reused patterns in `NOTICE`.
- Do not commit/push unless Forest explicitly asks. Do not run `cpz-publish`. No fake/stub code:
  every screen must call the real API or show a real error.
- Keep `LV_USE_DRAW_SW_ASM_NEON 0` on cross builds (host GCC 16 cannot compile BSP GCC 14 neon asm).
- Use `~/.agents/cpz/toolchains/cp0-aarch64-linux-gnu.cmake` (has `-nostdinc`).

---

### Task 1: Scaffold, toolchain, vendored cJSON, build skeleton

**Files:**
- Create: `/home/forest/Work/projects/artex-pocket/{CMakeLists.txt,CMakePresets.json,cmake/,src/,tests/,scripts/,assets/,config/,third_party/cjson/}`
- Create: `LICENSE` (AGPL-3.0), `NOTICE`, `app-builder.json`, `PUBLISH.md`, `config/artex-pocket.conf`
- Create: `assets/images/artex-pocket.png` (256×256), `.desktop` template

**Interfaces:**
- Produces binary target `artex-pocket`; app-builder metadata; toolchain presets.

- [ ] **Step 1: Scaffold from the official template into a temp dir, merge into project**

```bash
rm -rf /home/forest/tmp/artex-pocket
czdev new artex-pocket --dir /home/forest/tmp/artex-pocket --display-name "ARTEX Pocket" --no-git
cd /home/forest/Work/projects/artex-pocket
cp -r /home/forest/tmp/artex-pocket/CMakeLists.txt /home/forest/tmp/artex-pocket/CMakePresets.json \
      /home/forest/tmp/artex-pocket/cmake /home/forest/tmp/artex-pocket/src \
      /home/forest/tmp/artex-pocket/assets /home/forest/tmp/artex-pocket/config \
      /home/forest/tmp/artex-pocket/scripts /home/forest/tmp/artex-pocket/tests .
cp ~/.agents/cpz/toolchains/cp0-aarch64-linux-gnu.cmake cmake/toolchains/
grep -c nostdinc cmake/toolchains/cp0-aarch64-linux-gnu.cmake
mkdir -p .cache && ln -sfn ~/.local/share/cpz/sdk .cache/sdk_bsp-src
```

Expected: `grep` prints ≥1; scaffold files present. Rename project identifiers in `CMakeLists.txt`
to `artex-pocket` (`project(artex-pocket VERSION 0.1.0 LANGUAGES C CXX)`), display name `ARTEX Pocket`.

- [ ] **Step 2: Copy proven platform patterns from ThreatMatrix (MIT) with attribution**

Copy and adapt (rename `threatmatrix` → `artex-pocket`, `THREATMATRIX_LOOT` → `ARTEX_POCKET_DATA`):
`src/platform/{backlight.*,framebuffer.*,linux_input.*,paths.*,screenshot_service.*,process_runner.*}`,
`src/app/{settings_store.*,i18n.*}`, `src/model/settings.*`, `src/view/widgets/{focus_list.*,base_widget.*}`,
`src/app/desktop_virtual_keypad.*`, `tests/{test_main.cpp,test_support.h}`, `scripts/run-tests.sh`.
Add `NOTICE` entry: "Reuses patterns/code from Threat Matrix (MIT), Copyright NaustudentX18."

- [ ] **Step 3: Vendor cJSON 1.7.19 and wire libcurl/cJSON in CMake**

```bash
cd /home/forest/Work/projects/artex-pocket
mkdir -p third_party/cjson && cd third_party/cjson
curl -fsSLo cjson.tar.gz https://github.com/DaveGamble/cJSON/archive/refs/tags/v1.7.19.tar.gz
tar -xzf cjson.tar.gz --strip-components=1 cJSON-1.7.19/cJSON.c cJSON-1.7.19/cJSON.h cJSON-1.7.19/LICENSE
rm cjson.tar.gz
sha256sum cJSON.c cJSON.h LICENSE > SHA256SUMS
cd /home/forest/Work/projects/artex-pocket
```

CMake: add `third_party/cjson/cJSON.c` to the model library with include dir; desktop:
`find_package(CURL REQUIRED)` and link `CURL::libcurl`; cross: `cm0_find_library(CURL_LIBRARY curl
libcurl.so libcurl.so.4)` with include `${CM0_SYSROOT}/usr/include/aarch64-linux-gnu` and fail loudly
if missing. Add `Threads::Threads` on desktop (`find_package(Threads REQUIRED)` / `-lpthread` on cross).

- [ ] **Step 4: Metadata, license, icon, config**

`app-builder.json`:

```json
{
  "app_name": "ARTEX Pocket",
  "package_name": "artex-pocket",
  "version": "0.1.0",
  "description": "ARTEX operator console for Cardputer Zero",
  "store": {
    "summary": "Full ARTEX pentest control from Cardputer Zero",
    "description": "Operator console for a self-hosted ARTEX server: tasks, live activity, approval gate, findings and evidence, traffic, chat and reports, with field capture tools.",
    "categories": ["Security", "System Tools"],
    "screenshots": ["screenshot/01-dashboard.png", "screenshot/02-task.png", "screenshot/03-approval.png", "screenshot/04-finding.png"],
    "icon": "assets/images/artex-pocket.png",
    "license": "AGPL-3.0-only",
    "source_repo": "https://github.com/NaustudentX18/artex-pocket",
    "author": {"github": "NaustudentX18", "display_name": "NaustudentX18"},
    "share_code": "ARTX",
    "permissions": {"camera": false, "microphone": false, "imu": false, "network": true, "additional_hardware": true, "background_service": false, "external_display": false}
  }
}
```

Generate a 256×256 radar/shield icon:

```bash
python3 ~/.agents/cpz/tools/generate_app_icon.py --app-name "ARTEX Pocket" \
  --summary "Autonomous pentest console with radar and shield" --size 256 \
  --out /home/forest/Work/projects/artex-pocket/assets/images/artex-pocket.png
```

Copy `cmake/templates/threatmatrix.desktop.in` pattern to `artex-pocket.desktop.in` with
`Name=ARTEX Pocket`, `Comment=ARTEX operator console`, `Exec=/usr/bin/artex-pocket`,
`Icon=share/images/artex-pocket.png`, `Terminal=false`, `Type=Application`, `Categories=Security;Network;`.
Create `PUBLISH.md` from skill asset with known fields and TODO for publish date; add `LICENSE`
(AGPL-3.0 text) and `NOTICE`. Replace package path references in `cmake/cm0-package.cmake` to
`artex-pocket`; install `config/artex-pocket.conf` to `/etc`.

- [ ] **Step 5: Verify skeleton builds on both targets**

```bash
cd /home/forest/Work/projects/artex-pocket
cpz-cmake --preset linux-x86-64 && cpz-cmake --build --preset linux-x86-64-rel -j6
cpz-cmake --preset cp0-cross && cpz-cmake --build --preset cp0-cross-rel -j6
aarch64-linux-gnu-readelf -h build/cp0-cross/Release/artex-pocket | grep Machine
```

Expected: desktop binary starts/shows blank window; cross binary `AArch64`; `ldd` check of NEEDED
against BSP done in Task 12.

---

### Task 2: JSON helpers and ARTEX DTOs

**Files:**
- Create: `src/model/json_util.{h,cpp}`, `src/model/art_dto.{h,cpp}`
- Test: `tests/test_art_dto.cpp`, fixtures `tests/fixtures/{tasks,pending,finding,activity,profiles}.json`

**Interfaces:**
- `model::Json` RAII around `cJSON*`; `parse(text, &error)` returns optional; helpers
  `get_string/get_int64/get_bool/get_double/get_array/get_object`.
- `model::TaskDto`, `PendingDto`, `FindingDto`, `ActivityDto`, `LlmProfileDto`, `HealthDto`,
  `TaskListDto` with `parse_task(const cJSON*)` etc. and `bool ok` + `error` on parse failure.

- [ ] **Step 1: Write failing tests (exact assertions)**

```cpp
// tests/test_art_dto.cpp (excerpt)
#include "test_support.h"
#include "model/art_dto.h"
#include <fstream>
#include <sstream>

static std::string read_fixture(const char* name) {
    std::ifstream f(std::string("tests/fixtures/") + name);
    std::ostringstream s; s << f.rdbuf(); return s.str();
}

TEST(art_dto_parses_task_list_and_safety_fields) {
    std::string err;
    auto dto = model::parse_task_list(read_fixture("tasks.json"), &err);
    CHECK(dto.has_value());
    CHECK_EQ(dto->tasks.size(), 2u);
    CHECK_EQ(dto->tasks[0].id, "7");
    CHECK_EQ(dto->tasks[0].status, "running");
    CHECK(!(dto->tasks[0].turbo));
    CHECK(dto->tasks[0].target_gate);
    CHECK_EQ(dto->tasks[0].goals_met, 1);
    CHECK_EQ(dto->tasks[0].goals_total, 3);
}

TEST(art_dto_parses_pending_risk_and_tool_input) {
    std::string err;
    auto p = model::parse_pending_list(read_fixture("pending.json"), &err);
    CHECK(p.has_value());
    CHECK_EQ(p->size(), 1u);
    CHECK_EQ((*p)[0].risk.level, "high");
    CHECK((*p)[0].risk.score >= 70);
    CHECK((*p)[0].tool_input_json.find("nmap") != std::string::npos);
}
```

Fixtures: minimal JSON matching RESEARCH §2 shapes (tasks with `turbo:false,target_gate:true`;
pending with `risk`, `tool_input` object; finding with `evidence`, `verification_status`,
`poe_level`; activity with `id`, `kind`, `text`; profiles array). Keep real secret-free samples
captured from the smoke server in Plan 0.

- [ ] **Step 2: Run tests, confirm failure (undefined symbols), implement, rerun**

Add to `scripts/run-tests.sh`: `test_art_dto|src/model/art_dto.cpp src/model/json_util.cpp third_party/cjson/cJSON.c`.

Implementation rules: missing `turbo`/`target_gate` in a Task DTO → `false` default (display only);
unknown fields ignored; numbers stringified when API sends IDs as strings (`id` may be string or
number); `tool_input` preserved as compact JSON text via `cJSON_PrintUnformatted` for display.

- [ ] **Step 3: Verify all tests pass** (`./scripts/run-tests.sh` → `pass test_art_dto`).

---

### Task 3: HTTP client (libcurl worker thread) + mock server tests

**Files:**
- Create: `src/platform/http_client.{h,cpp}`
- Create: `tests/mock_server.{h,cpp}` (POSIX TCP server on 127.0.0.1:0: `expect(method,path,status,body)`, `url(path)`, `last_auth_header()`, request capture, SSE mode added in Task 4)
- Test: `tests/test_http_client.cpp`

**Interfaces:**
- `struct HttpRequest { std::string method, url, body; std::vector<std::string> headers; long timeout_ms = 15000; size_t max_bytes = 1024*1024; }`
- `struct HttpResponse { long status = 0; std::string body; std::string error; bool ok() const { return status >= 200 && status < 300; } }`
- `class HttpClient { void set_token(std::string); void start(HttpRequest, std::function<void(HttpResponse)> cb); void cancel(); bool busy() const; }`
- Callback always invoked on the UI thread via `drain()` called by an `lv_timer` (inject drain callback
  for tests through `set_dispatch(std::function<void(std::function<void()>)>)`).

- [ ] **Step 1: Write failing test**

```cpp
// tests/test_http_client.cpp (excerpt)
TEST(http_client_sends_bearer_and_parses_json_post) {
    MockServer srv;
    srv.expect("POST", "/api/auth/login", 200, R"({"token":"t-123"})");
    platform::HttpClient c; c.set_dispatch([](auto fn){ fn(); });
    c.set_token("t-123");
    platform::HttpResponse out;
    platform::HttpRequest req; req.method = "GET"; req.url = srv.url("/api/me");
    c.start(req, [&](platform::HttpResponse r){ out = r; });
    c.wait_idle_for_test();
    CHECK_EQ(srv.last_auth_header(), "Bearer t-123");
    CHECK_EQ(out.status, 200L);
}

TEST(http_client_caps_response_and_reports_401) {
    MockServer srv; srv.expect("GET", "/api/tasks", 401, R"({"error":"Unauthorized"})");
    platform::HttpClient c; c.set_dispatch([](auto fn){ fn(); });
    bool auth_expired = false; c.set_auth_expired_callback([&]{ auth_expired = true; });
    platform::HttpResponse out;
    platform::HttpRequest req; req.method = "GET"; req.url = srv.url("/api/tasks");
    c.start(req, [&](auto r){ out = r; });
    c.wait_idle_for_test();
    CHECK_EQ(out.status, 401L); CHECK(auth_expired);
}
```

- [ ] **Step 2: Implement with libcurl easy API on a dedicated worker thread**

Rules: `CURLOPT_NOSIGNAL 1`; `CURLOPT_URL`; `CURLOPT_CUSTOMREQUEST`; headers include
`Authorization: Bearer <token>` when set, `Content-Type: application/json` when body non-empty,
`Accept: application/json`; write callback aborts when `max_bytes` exceeded (return 0, set
`CURLOPT_ERRORBUFFER` → `"response exceeds N bytes"`); `CURLOPT_TIMEOUT_MS timeout_ms`;
`CURLOPT_CONNECTTIMEOUT_MS 5000`; `CURLOPT_FOLLOWLOCATION 0` (never leak Bearer to redirects);
`CURLOPT_CAINFO` optional via `config`; non-2xx body preserved as `{error}`; cancel sets atomic flag
checked in progress callback (`CURLOPT_XFERINFOFUNCTION`); join thread on destructor. Never call
libcurl globally-unsafe APIs from two threads without `curl_global_init(CURL_GLOBAL_DEFAULT)` once
in `main`.

- [ ] **Step 3: Add 401 auth-expired test, timeout test, too-large test**; run `./scripts/run-tests.sh`.

Expected: all pass; no test depends on external network.

---

### Task 4: SSE parser and SSE client

**Files:**
- Create: `src/model/sse_parser.{h,cpp}`, `src/platform/sse_client.{h,cpp}`
- Test: `tests/test_sse.cpp` (extends `tests/mock_server.*` with a streaming SSE mode)

**Interfaces:**
- `class SseParser { void feed(std::string_view chunk); std::vector<SseEvent> take_events(); bool saw_comment() const; }`
  with `struct SseEvent { std::string id; std::string data; }`.
- `class SseClient { void start(url, token, since, on_event, on_error); void stop(); }` — reconnects
  1/2/4/8 s capped 30 s, sends `Last-Event-ID` + `?since=`, stops on 401 (`auth_expired` callback) or
  explicit stop; idle watchdog 60 s (no bytes) triggers reconnect.

- [ ] **Step 1: Failing parser tests**

```cpp
TEST(sse_parses_id_data_multiline_and_comments) {
    model::SseParser p;
    p.feed(": ok\n\nid: 42\ndata: {\"a\":1}\n\n");
    auto ev = p.take_events(); CHECK_EQ(ev.size(), 1u); CHECK_EQ(ev[0].id, "42");
    p.feed("id: 43\ndata: line1\ndata: line2\n\n");
    ev = p.take_events(); CHECK_EQ(ev.size(), 1u); CHECK_EQ(ev[0].data, "line1\nline2");
    p.feed("data: split-"); auto e0 = p.take_events(); CHECK_EQ(e0.size(), 0u);
    p.feed("frame\r\n\r\n"); ev = p.take_events(); CHECK_EQ(ev.size(), 1u);
    CHECK_EQ(ev[0].data, "split-frame");
}
```

- [ ] **Step 2: Implement parser (pure, no libcurl) and SSE client (libcurl write callback feeds parser; posts batches to inbox).**
- [ ] **Step 3: Mock SSE server test**: serve `: ok`, history ids 1..3, then live id 4 after 50 ms;
  assert events order and `Last-Event-ID` on forced reconnect. Run `./scripts/run-tests.sh`.

---

### Task 5: Settings, auth flow, app shell, navigation, i18n, screenshot harness

**Files:**
- Modify: `src/app/settings_store.*`, `src/platform/paths.*`, `src/model/settings.*`
- Create: `src/viewmodel/app_viewmodel.{h,cpp}`, `src/view/screens/{connect_screen,home_screen,settings_screen}.{h,cpp}`, `src/app/application.{h,cpp}` (adapt template)
- Test: `tests/test_state.cpp`, `tests/test_settings_store.cpp`

**Interfaces:**
- `AppViewModel` holds `ConnectionState {Disconnected, Checking, NeedsLogin, Authenticated, Error}`,
  `set_server_url`, `login(username,password)`, `logout()`, `refresh_health()`, `poll_dashboard()`,
  `drain_events()`.
- Settings keys: `server_url` (default `http://100.105.91.3:8787`), `username`, `token`,
  `language`, `brightness_percent`, `screen_timeout_seconds`, `last_task`.

- [ ] **Step 1: Failing state tests**: login success sets token + Authenticated; login 401 sets error
  and does NOT overwrite saved token; 401 from any API call clears token and moves to NeedsLogin;
  logout POSTs `/api/auth/logout` then clears token; settings file written 0600 when token non-empty.
- [ ] **Step 2: Implement**; screen order: first-run → Connect (URL/user/password textareas, health
  line) → Home. Settings screen edits URL/username/language/brightness and Logout button (confirm).
- [ ] **Step 3: i18n scaffolding** with EN/JA/ZH tables (same mechanism as ThreatMatrix `i18n.*`);
  language change rebuilds screen stack immediately.
- [ ] **Step 4: Screenshot harness**: env `ARTEX_POCKET_SCREENSHOT=1` + `ARTEX_POCKET_VIEW=<name>`
  draws a view with fixture data, captures SDL renderer pixels / framebuffer, writes exact 320×170
  PNG to `screenshot/<name>.png`, exits 0. `scripts/make-screenshots.sh` runs views via `xvfb-run`.
- [ ] **Step 5: Verify**: tests pass; `xvfb-run -a build/linux-x86-64/Release/artex-pocket` with
  screenshot env produces 320×170 PNG; inspect visually.

---

### Task 6: Dashboard, Tasks, Task Detail, New Task wizard

**Files:**
- Create: `src/view/screens/{dashboard_screen,tasks_screen,task_detail_screen,new_task_screen}.{h,cpp}`, `src/viewmodel/tasks_model.{h,cpp}` (or extend AppViewModel)
- Create: `src/model/task_actions.{h,cpp}` (request builders + state transitions)
- Test: `tests/test_tasks.cpp`

**Interfaces (exact paths — see RESEARCH §2):**
- `GET /api/tasks`, `GET /api/tasks/{id}`, `GET /api/tasks/{id}/goals`, `GET /api/exploration/intents?task=`,
  `GET /api/tasks/{id}/coverage`, `GET /api/llm/profiles`, `GET /api/llm/pool`, `GET /api/exploration/findings/stats`.
- Builders (unit-tested): `build_create_task_body(goal, desc, profile_ids, options)` returning JSON with
  `"turbo": false` and `"target_gate": true` unless `options.explicit_turbo == true`;
  `build_control(action)`; `build_llm_chain(ids, active, rotate=false)`; `build_extend(seconds)`.
- Actions: pause, resume, resume_planning, extend, toggle target gate, toggle turbo (confirm dialog),
  change LLM chain, add/waive goal, list intents, scope add/delete, retarget (old_host,new_base_url),
  delete/archive with confirm.

- [ ] **Step 1: Failing tests**

```cpp
TEST(tasks_create_body_is_safe_by_default) {
    auto body = model::build_create_task_body("Inspect lab", "desc", {2,3}, model::TaskOptions{});
    CHECK_EQ(model::json_bool(body, "turbo"), false);
    CHECK_EQ(model::json_bool(body, "target_gate"), true);
    CHECK_EQ(model::json_bool(body, "llm_rotate"), false);
    CHECK_EQ(model::json_bool(body, "coverage_enabled"), true);
}
TEST(tasks_create_body_honours_explicit_turbo) {
    model::TaskOptions o; o.explicit_turbo = true;
    auto body = model::build_create_task_body("g", "d", {1}, o);
    CHECK_EQ(model::json_bool(body, "turbo"), true);
}
```

- [ ] **Step 2: Implement screens**
  - Dashboard: load health (version/isolation), tasks counts, pending count, findings stats, active
    LLM profile/pool. Rows as menu: Tasks / Approvals (badge) / Findings / Traffic / Chat / Report /
    LLM & System / Settings / Field(disabled in Phase 1 with "Phase 2" label).
  - Tasks list: poll 15 s while visible; row format `#id name | status | goals m/t | flags`; filter
    textarea by id/name/status; Enter → detail; `n` → New Task.
  - New Task wizard: goal (multiline textarea, required), description (optional), profile chain
    (ordered multi-select from `/api/llm/profiles`, default active profile), options (target gate ON,
    turbo OFF, timeout seconds, coverage ON, task mode goal|coverage), confirm page shows
    `Turbo: OFF · Target gate: ON`; Enter creates (`POST /api/tasks`), then pushes detail.
  - Task Detail: header status/id/name, metrics (goals, coverage %, tokens/cost, LLM profile/failover),
    scrollable actions; all mutations show resulting error text on failure and refresh on success.
- [ ] **Step 3: Verify** tests pass; simulate screenshots `dashboard`, `tasks`, `task-detail`,
  `new-task`; check no text overflows 320 px (use LV_LABEL_LONG_DOT and compact widths).

---

### Task 7: Live Activity screen (SSE)

**Files:**
- Create: `src/view/screens/activity_screen.{h,cpp}`, `src/model/activity_store.{h,cpp}`
- Test: `tests/test_activity_store.cpp`

**Interfaces:**
- `ActivityStore::apply(activity_json, &error)` appends to bounded ring (200), dedups by id,
  updates cursor; `set_since(id)`; `format_row(activity)`; `color_for_kind(kind)`.
- On open: `GET /api/exploration/activity/history?task=<id>&session=main&limit=100` (or generic
  `GET /api/exploration/activity?task=&limit=100`) to fill history, then start `SseClient` at
  `since=<cursor>`; reconnect preserves cursor; stop on screen pop.

- [ ] **Step 1: Failing tests**: ring cap/dedup/order; JSON entry with `kind`/`text`/`session`; live
  event id > cursor appended; stale id ignored; malformed JSON doesn't crash and increments error count.
- [ ] **Step 2: Implement screen**: 170−20 top chrome; list of lines (font 10) with kind color, session
  tag; footer cursor + stream status (LIVE / reconnecting in Ns); `Enter` → detail text wrapped with
  scrolling; `s` toggles stream; auto-scroll when at bottom.
- [ ] **Step 3: Verify** tests; screenshot `activity`.

---

### Task 8: Approvals (pending, detail, decisions, rules/scope/pins)

**Files:**
- Create: `src/view/screens/{approvals_screen,approval_detail_screen,system_rules_screen}.{h,cpp}`,
  `src/viewmodel/approvals_model.{h,cpp}`
- Test: `tests/test_approvals.cpp`

**Interfaces:**
- `GET /api/intercept/pending` → `{pending}`; `GET /api/intercept/pending/{id}`;
  `POST /api/intercept/pending/{id}/decide {decision, allow_egress}`;
  `POST /api/intercept/pending/batch-decide {ids, decision, allow_egress}`;
  `POST /api/intercept/pending/{id}/always-allow`;
  `GET /api/intercept/history?page=&size=`; `GET /api/tasks/{id}/target-pins`;
  `POST /api/tasks/{id}/target-pins/{pid}/revoke`; `GET/POST /api/tasks/{id}/scope`; task rules.
- `build_decide(id, decision, allow_egress)` unit-tested; `requires_confirm` state machine: default
  button = Deny; Allow needs confirm activation; always-allow confirm names rule.

- [ ] **Step 1: Failing tests**: decide body for allow/deny/allow_egress; pending filtered by task;
  risk level mapping to badge color; state transitions after decide (row removed, error keeps row);
  batch ids deduped/positive; 401 → auth expired.
- [ ] **Step 2: Implement**:
  - Approvals list: ALL pending and per-task filter; row shows risk score/level badge, task, agent,
    tool, first 40 chars of target/command from `tool_input` (prefer `command`/`url`/`target` key,
    else compact JSON); refresh every 10 s; `Enter` opens detail.
  - Detail: header risk badge; lines agent/tool/task/reason; scrollable full `tool_input` pretty JSON;
    risk reasons; sandbox egress note; toggle `Allow egress` (off); buttons Deny (default), Allow,
    Always-allow. After decide show server result (`ok`, `egress_granted`, `egress_error`) and pop.
  - Task detail extras: target pins list + revoke, scope list + add (kind/value/reason) + delete,
    task intercept rules list (read-only), toggle target gate/turbo (confirm).
  - History screen: decisions with decided_by/status (read-only).
- [ ] **Step 3: Verify** tests; screenshot `approvals`, `approval-detail`; manual safety check that
  default focus is Deny and Allow requires confirm.

---

### Task 9: Findings, evidence, traffic

**Files:**
- Create: `src/view/screens/{findings_screen,finding_detail_screen,traffic_screen,traffic_detail_screen}.{h,cpp}`,
  `src/model/mask.{h,cpp}` (header masking), `src/viewmodel/findings_model.*`
- Test: `tests/test_findings.cpp`, `tests/test_mask.cpp`

**Interfaces:**
- Findings list: global paged `GET /api/exploration/findings?page=&limit=&severity=&status=&verification_status=&q=`
  → `{items,total,page,page_size}`; if entered from a task, `GET /api/exploration/findings?task=<id>` (array).
- Detail `GET /api/exploration/findings/{id}?context_task=`; bindings
  `GET /api/exploration/findings/{id}/traffic`; body `GET .../traffic/{binding}/body?side=request&offset=`;
  edits `PATCH /api/exploration/findings/{id}`; actions retest (`POST .../retests {notes}`),
  deepen (`POST .../deepen {description}`), delete, export `GET /api/exploration/findings/export?format=md-single|csv|json&scope=filtered|all|selected`.
- Traffic `GET /api/traffic?page=0&size=50&...`, `GET /api/traffic/exchange?id=`,
  `POST /api/traffic/replay`, `GET /api/traffic/export/har`.
- Masking: `mask_headers(raw_headers)` replaces values for Authorization, Cookie, Set-Cookie,
  X-Api-Key, Proxy-Authorization with `***`.

- [ ] **Step 1: Failing tests**: finding list paging; severity/status filter query building; detail
  fields; body offset append; mask function (case-insensitive); export URL; 64 KiB body display cap.
- [ ] **Step 2: Implement screens**:
  - Findings list: filters (severity cycle, status cycle, verification cycle, search), row severity
    badge/status/name; Enter detail; export action prompts format and saves to data root.
  - Finding detail: scrollable summary/evidence/report (sections), verification/POE, assets; status/
    report state/severity pickers; retest notes prompt; deepen prompt; delete confirm; traffic
    bindings list → body preview (masked); lineage button showing node names (counts) from
    `/lineage`.
  - Traffic: filter row (host/method/status/q), exchange list; detail headers masked + body preview
    (truncated + offset fetch); replay confirm; export HAR to data root.
- [ ] **Step 3: Verify** tests; screenshots `findings`, `finding-detail`, `traffic`, `traffic-detail`.

---

### Task 10: Chat, Report, LLM/System screens

**Files:**
- Create: `src/view/screens/{chat_screen,report_screen,llm_screen,system_screen}.{h,cpp}`,
  `src/viewmodel/chat_model.*`
- Test: `tests/test_chat.cpp`

**Interfaces:**
- Chat: `POST /api/chat?task=<id> {message}` → 202/200; poll `GET /api/tasks/{id}/chat/status`;
  transcript from activity stream (`session=main` / chat kind) + own messages; stop
  `POST /api/tasks/{id}/chat/stop`; sessions `GET /api/exploration/main-sessions?task=`,
  `POST /api/exploration/main-session/new?task=`.
- Report: `GET /api/report?task=<id>` (text, cap 2 MiB), render in scrollable label; save action
  writes `data_root()/exports/report-task-<id>-<timestamp>.md`.
- LLM: `GET /api/llm/profiles`, `POST /api/llm/profiles/active {"id"}`, `GET /api/llm/pool`,
  `POST /api/llm/pool/reset {"id"}`; show name/model/ctx/config flags; editing profile optional
  (name, model, base_url, context_window_k, reasoning_effort, api_key blank=keep) only behind
  confirm.
- System: health/isolation, skills list, MCP servers list, logs tail (`GET /api/logs?limit=50`).
- Chat send builder unit-tested: message required non-empty; task id in query.

- [ ] **Step 1: Failing tests**: chat message payload; busy state disables send; report save path
  unique + content written; profile list parse (active flag); pool reset body.
- [ ] **Step 2: Implement screens** per spec §4 rows 12–15.
- [ ] **Step 3: Verify** tests; screenshots `chat`, `report`, `llm`, `system`.

---

### Task 11: End-to-end mock server journey + screenshot suite

**Files:**
- Create: `tests/test_journey.cpp` (extend `tests/test_support.h` MockServer with a router for the
  journey endpoints) and `scripts/make-screenshots.sh` view list.

- [ ] **Step 1: Journey test** (no LVGL): using `AppViewModel` + `HttpClient`/`SseClient` against the
  mock: connect/health → login → list tasks → create task (assert safe JSON) → open SSE stream →
  pending appears → decide allow → finding appears → set status → report text → logout. Asserts
  every state transition and that no callback touches UI from a worker thread (dispatch injection
  tracks thread).
- [ ] **Step 2: Screenshot script** runs all views: `connect, dashboard, tasks, task-detail,
  new-task, activity, approvals, approval-detail, findings, finding-detail, traffic,
  traffic-detail, chat, report, llm, system, settings`; each PNG is exactly 320×170; verify with
  `file`/identify.
- [ ] **Step 3: Run** `./scripts/run-tests.sh` (all pass) and `./scripts/make-screenshots.sh`
  (PNGs produced); visually inspect all.

---

### Task 12: Cross build, package, install, live device verification

**Files:** package output `dist/artex-pocket_0.1.0_rev1_arm64.deb`; `PUBLISH.md` update.

- [ ] **Step 1: Cross build + package**

```bash
cd /home/forest/Work/projects/artex-pocket
cpz-cmake --preset cp0-cross && cpz-cmake --build --preset cp0-cross-rel -j6
cpack --preset cp0-cross-deb
aarch64-linux-gnu-readelf -h build/cp0-cross/Release/artex-pocket | grep Machine
dpkg-deb --info dist/artex-pocket_0.1.0_rev1_arm64.deb
dpkg-deb --contents dist/artex-pocket_0.1.0_rev1_arm64.deb | head -30
```

Expected: AArch64; package includes `/usr/bin/artex-pocket`, `/usr/share/APPLaunch/applications/artex-pocket.desktop`,
`/usr/share/APPLaunch/share/images/artex-pocket.png` (and any media dirs). Check `ldd` of a copy
against BSP/device; all NEEDED resolve (`libcurl.so.4`, LVGL deps).

- [ ] **Step 2: Resolve and deploy to FogoPuter** (device may be offline; resolve by MAC
  `f0:40:af:90:71:42`, e.g. `ssh fogo@Fogoputer` after power-on; check `cat /proc/fb` = panel-mipi-dbid)

```bash
scp dist/artex-pocket_0.1.0_rev1_arm64.deb fogo@Fogoputer:/tmp/
ssh fogo@Fogoputer 'systemctl --user is-active APPLaunch.service || true'
ssh fogo@Fogoputer 'sudo -n dpkg -i /tmp/artex-pocket_0.1.0_rev1_arm64.deb && rm -f /tmp/artex-pocket_0.1.0_rev1_arm64.deb'
ssh fogo@Fogoputer 'ldd /usr/bin/artex-pocket | grep -q "not found" && echo MISSING_LIBS || echo ALL_LIBS_OK'
```

Expected: `ALL_LIBS_OK`; APPLaunch entry visible with icon (restart the unit scope that owns it:
probe `systemctl --user is-active APPLaunch.service` vs `systemctl is-active APPLaunch.service`).

- [ ] **Step 3: Live console verification** against sleeper ARTEX (Plan 0 complete): on the device
  log in, open a task, watch activity, approve/deny a pending request with the wizard, open a
  finding/evidence, open report, send a chat message; stop APPLaunch for manual framebuffer capture
  if needed and restart after. Capture 4 clean 320×170 screenshots to `screenshot/` with real data
  (dashboard, task detail/activity, approval detail, finding detail). Check RSS (`ps -o rss= -p $(pidof artex-pocket)`)
  under 80 MB.
- [ ] **Step 4: Store preflight** (no publish):

```bash
python3 ~/.agents/cpz/tools/prepublish_check.py --deb dist/artex-pocket_0.1.0_rev1_arm64.deb \
  --app-dir /home/forest/Work/projects/artex-pocket
```

Expected: passes; update `PUBLISH.md` with package path/size/sha256 and screenshot list; ask Forest
before any publish.

**Phase 1 exit gate:** host tests all pass; all listed screenshots exact 320×170; `.deb` installs and
launches on FogoPuter; live flows verified against sleeper ARTEX; no secrets in logs; no publish.
