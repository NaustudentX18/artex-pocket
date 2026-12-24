# ARTEX Pocket — Final Build Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Finish ARTEX Pocket as the intended Obsidian Command client: every operator path working, every screen looking like the design spec, device-verified, packaged, not published.

**Architecture:** Do not restart Plans 0–2. The server, console, and field tools already work. Finish the presentation layer and the typed operator actions that are still raw JSON or wrong payloads. Keep `AppViewModel` as the network boundary. Split `src/view/ui.cpp` only after a screenshot baseline, so the split cannot drop a working flow.

**Tech Stack:** C++17, LVGL 9.5, libcurl, vendored cJSON, Phosphor-Fill + Noto Sans Mono + Montserrat + Source Han CJK, `cpz-cmake`, FogoPuter framebuffer.

**Spec:** `docs/superpowers/specs/2026-12-23-artex-pocket-ui-redesign-design.md` (visual authority). Research: `docs/RESEARCH-UI-REDESIGN.md`. Concept board: `docs/design/ui-redesign/board.png`. This plan supersedes the unchecked boxes in `docs/superpowers/plans/2026-12-23-artex-pocket-ui-redesign.md` where that plan assumes a greenfield UI. Do not re-implement finished work listed below.

## Read first

1. This file.
2. The design spec, sections 2–6 (tokens, components, screens).
3. `docs/BUILD-HANDOVER.md` only for server/device gotchas. Its top "no code written" section is stale.
4. `skill://cardputer-zero-application` before any device or package step. `skill://cardputer-zero` before SSH.

## Already done — do not redo

Verified 2026-12-23. Host tests `./scripts/run-tests.sh` = **99/99** before the last UI-only edit (that edit does not touch the test binary).

- Plan 0: ARTEX v0.7.2 at `http://100.105.91.3:8787`, Tailscale-only. Seven Mac M6 LLM profiles. Notes: `/data/artex/DEPLOY-NOTES.md`. Operator JWT `/data/artex/.operator-token` (0600). Never print it.
- Plan 1 + 2: console and field modules, previous device verification in `docs/evidence/2026-12-23/FogoPuter-RESULTS.md`.
- Obsidian chrome already in the tree and installed: `src/view/theme.{h,cpp}`, `src/view/chrome.{h,cpp}`, `src/view/plots.{h,cpp}`, Phosphor fonts `src/view/fonts_icons_{16,20,28}.c`, mono `src/view/fonts_mono_{10,12}.c`, icon map `src/view/icons.{h,cpp}` + `icons_map.h`.
- Home command center: `/api/stats`, `/api/tokens/usage`, `/api/exploration/findings/stats`, `/api/target-gate/posture` via `AppViewModel::refresh_command()` / `command()`. Metric tiles + 2-column icon grid.
- Card rows, chat bubbles, confirm sheets. Turbo confirm requires `Y`, not Enter.
- Task workspace tabs WORK / TOOLS / SAFETY via `z`/`c` (`task_tab_`). Traffic detail pane BOTH / REQUEST / RESPONSE via `z`/`c` (`traffic_pane_`).
- Field HUD: live RSSI waterfall on packet/probe (`field_trace_` filled from `parse_tcpdump_80211_line`), RSSI spectrum + strong/mid/weak bars on Wi-Fi/BLE, host/port bars on nmap.
- Extra actions already wired in `Ui::build_rows`: add goal (min 80), retarget, task rules GET, coverage waive (payload is wrong — Task 2 fixes it), approval history/rules GET, LLM chain PUT via `task_set_llm`.
- Installed on FogoPuter: `dist/artex-pocket_0.1.0_rev1_arm64.deb` sha256 `d8b876d23336dfbbd02f7514c7a06a8c8fe2a00d289e65f76038b1e6e3671174`. `ldd` ALL_LIBS_OK. APPLaunch user unit restarted and active. Binary `/usr/bin/artex-pocket` 2654224 bytes at 16:09.
- Live exercise the same day, then cleaned up: USB `wlan1` monitor captured 30 beacons / 0 probe requests in 8 s on channel 6; `wlan0` stayed managed; `wlan1` restored; no tcpdump left. Scope POST 200. Traffic ingest 200 `ingested:1`, secrets not echoed. Assets POST 200 with `{"type":"ip","ip":...}` and `{"type":"service","service_name":...}`. Exercise tasks 5 and 6 deleted. `GET /api/tasks` was `{"active":"","tasks":[]}` after cleanup.

## Global Constraints

- 320×170 RGB565. AppBar y=0..24, content y=24..152, hints y=152..170. Target RSS ≤ 35 MB, hard ceiling 80 MB. ≤ 120 LVGL objects per screen.
- Keyboard only. `F`/`X` = up/down. `Z`/`C` = previous/next tab or pane. Enter opens. Esc short = back. Esc long ≥ 700 ms = clean exit. Every screen shows a `KeyHintBar`.
- Never call LVGL from worker threads. Drain async work on the UI thread via `AppViewModel::drain()`.
- Task create and every confirm must emit explicit `"turbo": false` and `"target_gate": true` unless the operator turns them on behind a danger confirm. Turbo confirm is `Y`. After this plan, Enter on a danger sheet is the safe choice (cancel). Non-danger Enter may still confirm when the sheet says so.
- Passwords are never stored or logged. JWT file 0600. Traffic Authorization/Cookie stay masked.
- Monitor mode only on USB `wlan1`. Never `wlan0`. Restore managed and kill tcpdump on stop, pop, long-Esc, SIGINT, SIGTERM.
- `LV_USE_DRAW_SW_ASM_NEON` stays 0. BSP toolchain `cmake/toolchains/cp0-aarch64-linux-gnu.cmake`. Device fb is `/dev/fb0` `panel-mipi-dbid`. `APPLaunch.service` is a **user** unit.
- Resolve FogoPuter by MAC `f0:40:af:90:71:42`, SSH `fogo@Fogoputer`. Do not trust a remembered IP.
- No commit, push, or `cpz-publish` unless Forest explicitly asks. The project is untracked inside `~/Work`; do not commit it into the parent repo.
- Do not print `/data/artex/.operator-token` or `/data/artex/.admin-password`.
- ARTEX has no chunked upload API. Uploads are multipart `POST /api/chat/upload?scope=task&id=<id>` field `file`.
- `POST /api/chat` may return 409 when the main agent is busy. Keep the capture marked synced and say chat failed.
- Goal text minimum is 80 characters. Coverage waive body is `{"cells":[{"surface","risk_area","actor"}],"reason":"..."}` with reason required. The current `{"item":"..."}` in `ui.cpp` is wrong.
- Assets body fields are `ip` / `service_name` / `open_ports[].service`, not `value` or `name`. `model::build_assets_body` is the correct builder. Do not hand-roll a second shape.
- P2 stays out: workspace file browser, notifications, companies, hooks.

## File map for the remaining work

```
src/view/ui.cpp                         shrink: router only after screens extract
src/view/screens/*.cpp                  one screen per file, created in Tasks 4–12
src/view/widgets/risk_gauge.cpp         approval arc
src/model/task_workspace.cpp            typed parsers + payload builders (host-tested)
src/model/ui_format.cpp                 already has format_compact_count / sum_token_usage
tests/test_task_workspace.cpp           waive/goal/intent/asset payload tests
scripts/make-screenshots.sh             add the new view names
docs/evidence/2026-12-23/FINAL-NOTES.md written in Task 15, not before
```

Do not create a second icon enum. `view::glyph(Icon)` and `view::icon_codes` already exist. New screens call those.

---

### Task 1: Baseline before any edit

**Files:** none, unless a test is already red.

- [ ] **Step 1:** `cd ~/Work/projects/artex-pocket && ./scripts/run-tests.sh`
  Expected: 99 pass. If lower, fix only the regression you can attribute to this tree. Do not "clean up" unrelated warnings in `art_dto.cpp`.
- [ ] **Step 2:** `cpz-cmake --build --preset linux-x86-64-rel -j6`
  Expected: `Release/artex-pocket` links. Do not reconfigure LVGL unless the preset is missing.
- [ ] **Step 3:** Screenshot the current chrome so later tasks can diff visually:

```bash
mkdir -p /tmp/artex-final-before
for v in theme_demo connect dashboard tasks task-detail approvals findings traffic traffic-detail chat report llm system settings field field-monitor field-wifi-scan; do
  ARTEX_POCKET_NO_ANIM=1 ARTEX_POCKET_SCREENSHOT=$v ARTEX_POCKET_SCREENSHOT_DIR=/tmp/artex-final-before \
    ./build/linux-x86-64/Release/artex-pocket
done
file /tmp/artex-final-before/*.png | awk '{print $1,$5,$7}'
```

  Expected: every PNG is 320 x 170.

**Acceptance:** tests green, binary links, before-shots saved. No source edits in this task.

---

### Task 2: Fix the wrong operator payloads

**Files:**
- Modify: `src/view/ui.cpp` waive call (search `coverage/waive`)
- Create: `src/model/task_workspace.h`, `src/model/task_workspace.cpp`
- Test: `tests/test_task_workspace.cpp`

**Interfaces produced:**

```cpp
namespace model {
std::string build_goal_body(const std::string& text, const std::string& vulnclass);
bool goal_text_ok(const std::string& text); // false when size < 80
std::string build_intent_control_body(const std::string& action, const std::string& reason, const std::string& mode);
std::string build_coverage_waive_body(const std::string& surface, const std::string& risk_area,
                                      const std::string& actor, const std::string& reason, std::string* error);
std::string build_retarget_body(const std::string& old_host, const std::string& new_base_url);
}
```

- [ ] **Step 1:** Add the test file using `TEST` / `CHECK_EQ` from `tests/test_support.h`. Assert:
  - `goal_text_ok` is false for 79 chars and true for 80.
  - `build_coverage_waive_body("http://192.168.4.34:8088/","auth","worker","operator waive", &err)` equals `{"cells":[{"surface":"http://192.168.4.34:8088/","risk_area":"auth","actor":"worker"}],"reason":"operator waive"}` and `err` is empty.
  - empty reason returns `""` and sets `err`.
  - `build_intent_control_body("cancel","user stop","hard")` contains `"action":"cancel"` and `"mode":"hard"`.
  - `build_retarget_body` emits `old_host` and `new_base_url`.
- [ ] **Step 2:** `./scripts/run-tests.sh` — the new test must fail first if the functions are missing, then pass after Step 3. Do not weaken an existing test.
- [ ] **Step 3:** Implement the builders. Replace the `ui.cpp` waive POST body so it calls `build_coverage_waive_body`. The waive editor must collect surface, risk area, actor, and reason. Do not send `{"item":...}`.
- [ ] **Step 4:** Re-run `./scripts/run-tests.sh`. Expected: 99 plus the new tests, 0 fail.

**Acceptance:** a waive request cannot be sent without a reason, and the JSON matches the contract above.

---

### Task 3: Shared widgets the screens are missing

**Files:**
- Create: `src/view/widgets/risk_gauge.cpp`, `src/view/widgets/tab_strip.cpp` (headers beside them)
- Modify: `src/view/chrome.h` only if a helper is missing. Do not fork a second palette.

The spec's RiskGauge is an arc 0–100 plus score and level. TabStrip is a horizontal row of labels with a cyan underline on the active tab.

- [ ] **Step 1:** `risk_gauge(parent, x, y, size, score, level, hex)` draws an `lv_arc` (range 0–100, value = score, indicator color = hex) and a 12 px score label. No business logic.
- [ ] **Step 2:** `tab_strip(parent, x, y, w, labels, active)` draws one chip per label. Active chip uses `theme::palette().cyan` text and a 2 px underline. Inactive uses `muted`.
- [ ] **Step 3:** Desktop build. Add a temporary `goto_view` name `widget-demo` that shows a gauge at 72/high and a 3-tab strip, screenshot it at 320×170, then keep the view for the audit. Delete it only in Task 15 if it is not useful.
- [ ] **Step 4:** `cpz-cmake --build --preset linux-x86-64-rel -j6` must succeed.

**Acceptance:** gauge and tab strip render without adding a second style system.

---

### Task 4: Connect, Settings, About

**Spec:** S1. Current connect is a card list. Make it the hero lockup plus a health pill.

**Files:** Modify `src/view/ui.cpp` connect/settings rows and `list_header` for Connect, or extract `src/view/screens/connect_screen.cpp` if you are already splitting. Do not drop Login, health check, password-not-stored, language cycle, brightness, field ack, logout confirm.

- [ ] **Step 1:** Connect content: title `ARTEX POCKET`, caption `TACTICAL COMMAND CLIENT`, server URL row, username row, masked password row, `Login / Connect`, `Check health`. Health pill text is `v0.7.2 isolated` in green when `health().ok`, `unreachable` in amber on error, `AUTH` in amber when `NeedsLogin`.
- [ ] **Step 2:** Settings stays grouped cards. About text keeps AGPL-3.0-only and the Threat Matrix MIT line already in `NOTICE`.
- [ ] **Step 3:** Screenshot `connect` and `settings`. Compare to `/tmp/artex-final-before`. The health line must be visible without opening a text page.

**Acceptance:** a saved token still skips to Home on `start()`. Logout still clears the token and returns to Connect.

---

### Task 5: New Task wizard

**Spec:** S3–S4. Current wizard is sequential edit overlays plus a confirm list. Keep `model::build_create_task_body`. Do not invent a second create payload.

- [ ] **Step 1:** Header on `NewTaskGoal`, `NewTaskDesc`, `NewTaskProfile`, `NewTaskConfirm` shows `1 Goal · 2 Context · 3 LLM · 4 Safety` with the current step in cyan.
- [ ] **Step 2:** Confirm step shows immutable pills `TURBO OFF` and `TARGET GATE ON` until the operator toggles them. Disabling the gate and enabling turbo already have confirms. Keep those. Turbo confirm stays `Y`.
- [ ] **Step 3:** Block create when `!model::goal_text_ok(new_goal_)` and set the error `goal must be at least 80 characters`. The existing add-goal path already checks length; the wizard must too.
- [ ] **Step 4:** Screenshot `new-task`. Host tests still pass. Do not create a live task in this task.

**Acceptance:** the confirm screen cannot hide the safe defaults, and a 79-character goal cannot be submitted.

---

### Task 6: Task workspace that matches the spec

**Spec:** S5. Current tabs filter a flat row list. Replace the header text with `tab_strip` and a hero card.

**Files:** Modify `src/view/ui.cpp` `render()` / `render_list` for `Page::TaskDetail`, or extract `src/view/screens/task_workspace.cpp`.

- [ ] **Step 1:** Above the rows, draw a hero card: goal truncated to 2 lines, pills `TURBO OFF/ON`, `GATE ON/OFF`, goals `m/t`, token count. Use `vm_.task_detail()`.
- [ ] **Step 2:** `tab_strip` labels `Work`, `Tools`, `Safety`, active = `task_tab_`. `z`/`c` still cycle and reset `selected_` to 0.
- [ ] **Step 3:** Work rows stay Activity, Approvals, Findings, Chat, Report. Tools rows stay Goals, Intents, Scope, pins, rules, coverage, retarget, add goal. Safety rows stay pause, gate, turbo, LLM chain, delete.
- [ ] **Step 4:** Intent row is not a raw JSON dump as the only action. From the Intents text page, keys: `p` pause/resume, `c` cancel (reason required, mode `soft` default, `h` switches to `hard`), `r` rerun. Bodies go through `build_intent_control_body`. If the intents JSON has no `id`, show the error instead of posting.
- [ ] **Step 5:** Screenshots `task-detail` (Work), and a second shot after forcing `task_tab_ = 1` in `goto_view` when the name is `task-tools`.

**Acceptance:** `z`/`c` changes both the strip and the rows. Delete still confirms. Turbo still requires `Y`.

---

### Task 7: Approvals inbox

**Spec:** S7–S8. Pending cards exist. History and rules are raw JSON pages. Detail is a text dump.

- [ ] **Step 1:** Approvals header is a 3-way strip `Pending · History · Rules`, same `z`/`c` pattern as task tabs. Add `approval_tab_` next to `task_tab_`.
- [ ] **Step 2:** Pending rows keep risk level and score. Selected row opens detail.
- [ ] **Step 3:** Detail draws `risk_gauge` from `PendingDto::risk` and a mono block of `tool_input_json` (already masked by the model if the masker runs; if not, run `model::mask` on Authorization/Cookie before display). Keys stay: Enter or the labeled safe key denies, `a` allows, `e` toggles egress, `w` always-allow. Each mutating action opens a confirm sheet.
- [ ] **Step 4:** History and rules parse the JSON into rows (`status`, `tool`, `decided_by` / `pattern`, `enabled`). If parse fails, show the error string, not a silent empty list.
- [ ] **Step 5:** Screenshots `approvals` and `approval-detail`.

**Acceptance:** Deny remains the safe default. A 409 or error stays on the row as `vm_.error_message()`, which the app bar already shows in red.

---

### Task 8: Findings

**Spec:** S9. List, detail, filters, export, retest, deepen, delete already exist. Stats strip is one header line.

- [ ] **Step 1:** Findings content starts with four pills: `CRIT n` red, `HIGH n` amber, `MED n` cyan, `LOW n` muted, from `command()`.
- [ ] **Step 2:** Detail hero shows severity, status, verification, confidence. Evidence JSON renders as separate cards when it is a JSON array; otherwise the raw string.
- [ ] **Step 3:** Export sheet cycles `md-single`, `csv`, `json` via `x`, using the existing `build_findings_export_url`. Do not hard-code only md-single if that helper already accepts the format.
- [ ] **Step 4:** Groups and asset tree are a view toggle `g` / `a` that fetches `/api/exploration/findings/groups` and `/api/exploration/findings/asset-tree` and renders name + count rows. Empty `items` shows `No groups`, not a crash.
- [ ] **Step 5:** Screenshot `findings` and `finding-detail`.

**Acceptance:** filter keys `s`/`t`/`v`/`f` still work. Delete still confirms.

---

### Task 9: Traffic

**Spec:** S10. List and masked detail exist. Pane switch exists.

- [ ] **Step 1:** List row accent by status: 2xx green, 3xx cyan, 4xx amber, 5xx red. Method stays in the label.
- [ ] **Step 2:** Detail uses `tab_strip` `Request · Response` bound to `traffic_pane_` (drop the BOTH pane or keep it as a third chip labeled `Both`). Headers stay masked. Body cap stays 32 KiB.
- [ ] **Step 3:** Empty traffic when `command().traffic_enabled == false` shows `Traffic capture is off` instead of `(no traffic)`.
- [ ] **Step 4:** Screenshot `traffic` and `traffic-detail`.

**Acceptance:** replay still confirms. HAR export still writes under the exports dir.

---

### Task 10: Chat and Report

**Spec:** S11–S12. Bubbles exist. Activity lines are not yet folded into the transcript. Report is a mono scroll.

- [ ] **Step 1:** Chat transcript shows `vm_.chat_lines()` as bubbles and the latest activity entries that belong to the main session as collapsed step rows (kind + one line). Cap the visible set at 8 rows so the object budget holds. `Enter` still opens the composer. `s` still stops.
- [ ] **Step 2:** A 409 sets the status note `agent busy — message not delivered` and does not clear the typed draft if the edit overlay is still open. The existing `send_chat` path must surface `chat_status_note_`.
- [ ] **Step 3:** Report view keeps markdown as wrapped text. `s` still saves. Header shows the task id. Empty report says `No report yet`.
- [ ] **Step 4:** Screenshots `chat` and `report`.

**Acceptance:** sending still calls `send_chat(task_id, message)` and does not store the password or JWT in the bubble.

---

### Task 11: LLM hub and System hub

**Spec:** S13 area in the redesign plan (profiles, pool, usage, skills, MCP, logs, audit).

- [ ] **Step 1:** LLM list rows show name, model, context window, and a `*` on `is_default`. Enter still asks before `set_active_profile`. Add a row `Reset breaker` that confirms and calls `reset_pool` for the selected id.
- [ ] **Step 2:** System rows stay Skills, MCP, Logs, Health. Add Audit as a text page from `GET /api/audit?limit=30`. Parse failure shows the body, truncated to 4 KiB.
- [ ] **Step 3:** Screenshots `llm` and `system`.

**Acceptance:** no profile switch without a confirm. Pool reset does not run on Enter from the list without that confirm.

---

### Task 12: Field HUD polish

**Spec:** S14. Waterfall and bars exist. Empty and restore states must be honest.

**Files:** `src/view/ui.cpp` `render_field_hud`, `field_poll_tool`, `field_stop_tool`.

- [ ] **Step 1:** Packet/probe caption includes the live counts already in `field_lines_` (`frames`, `mgmt`, `data`, `ctrl`) and `LIVE` only while `field_running_`.
- [ ] **Step 2:** Probe with zero probe requests shows `No probe requests yet` on the bar row, not a fake RSSI series. The synthetic `for i in 0..48` fallback in `render_field_hud` may run only when `suppress_network_` is true (screenshot mode). Remove it from the live path.
- [ ] **Step 3:** Wi-Fi scan caption uses `field_status_` (`done: N networks` / `scanning`). Do not label a live scan `idle` after results exist.
- [ ] **Step 4:** Stop and SIGTERM paths already restore managed mode. Re-read `field_stop_tool` and the signal handler. Do not add a second restore that races the first. Screenshot `field-monitor` and `field-wifi-scan`.

**Acceptance:** a live probe screen with no probes does not invent RSSI bars. Screenshot mode may still seed `field_trace_` in `goto_view`.

---

### Task 13: Language pass

**Files:** `src/app/i18n.cpp`, screenshot loop.

- [ ] **Step 1:** Add JA and ZH strings for the new labels: `Work`, `Tools`, `Safety`, `Pending`, `History`, `Rules`, `No probe requests yet`, `Traffic capture is off`, `goal must be at least 80 characters`, `agent busy`.
- [ ] **Step 2:** Screenshot `dashboard`, `tasks`, `settings` with `ARTEX_POCKET_LANG=ja` and `zh`. Fix any label that draws as a box (missing CJK glyph). Icons and mono fonts stay Latin.
- [ ] **Step 3:** Switching language in Settings still calls `vm_.set_language` and `render()` so the font swap is immediate.

**Acceptance:** ja and zh dashboard screenshots are 320×170 and contain no `.notdef` boxes on the titles you added.

---

### Task 14: Host regression

- [ ] **Step 1:** `./scripts/run-tests.sh` — all previous tests plus `test_task_workspace.cpp` pass.
- [ ] **Step 2:** Rebuild desktop. Run the screenshot loop from Task 1 into `/tmp/artex-final-after`. Every file 320×170.
- [ ] **Step 3:** Open the after shots for `dashboard`, `task-detail`, `approvals`, `field-monitor`, `chat`. Reject the build if a screen is a raw JSON page that Task 6–10 was supposed to replace, or if the field waterfall is missing in screenshot mode.

**Acceptance:** no red tests, no clipped 320×170 frame.

---

### Task 15: Device install and live sign-off

**Files:** `docs/evidence/2026-12-23/FINAL-NOTES.md` (create only after the checks below). Update `PUBLISH.md` sha256. Do not publish.

- [ ] **Step 1:** Cross-build and package.

```bash
cpz-cmake --build --preset cp0-cross-rel -j6
cpack --preset cp0-cross-deb
sha256sum dist/artex-pocket_0.1.0_rev1_arm64.deb
python3 ~/.agents/cpz/tools/prepublish_check.py --deb dist/artex-pocket_0.1.0_rev1_arm64.deb --app-dir .
```

- [ ] **Step 2:** `./scripts/verify-device.sh fogo@Fogoputer`. Expected: `ALL_LIBS_OK`, user `APPLaunch.service` restarted.
- [ ] **Step 3:** Stop the user unit, launch `/usr/bin/artex-pocket` with the existing 0600 JWT, drive Home → Tasks → a task → Work/Tools/Safety with the uinput helper `~/.agents/cpz/tools/uinput_keyboard.py`, capture `/dev/fb0` (320×170, 108800 bytes) for Home and Field monitor. Restart APPLaunch after. Do not leave a second writer on `/dev/fb0`.
- [ ] **Step 4:** Field hardware, then restore:
  - Wi-Fi scan on `wlan0`. `iw dev wlan0 info` stays `type managed`.
  - Monitor on `wlan1` only. Counts move or the HUD says waiting. Stop restores `type managed` and `pgrep tcpdump` is empty.
  - Probe: if no probe requests appear in 20 s, write that boundary. Do not invent rows.
  - BLE and nmap against `192.168.4.34` only. Not a wide scan.
- [ ] **Step 5:** One live sync: upload a capture to a task created with `"turbo": false` and `"target_gate": true`, push assets via the app button (it must call `build_assets_body`), push scope, then pause and delete that task. Confirm `GET /api/tasks` does not still list the exercise name.
- [ ] **Step 6:** Write `FINAL-NOTES.md` with commands, sha256, RSS (`ps -o rss=`), and the probe boundary. Update `PUBLISH.md` sha256. Ask Forest whether to submit. Do not run `cpz-publish`.

**Acceptance:** package installed, launcher entry visible, monitor restored, no exercise task left, no secrets in the notes.

---

## Out of scope

- Store publish.
- Workspace file browser, notifications, companies, hooks.
- Changing Mac llama-swap config.
- Rewriting ARTEX server.
- Committing into `~/Work`.

## Fresh-chat first actions

1. Read this file, then the design spec sections 2–6.
2. Run Task 1 before editing.
3. Execute Tasks 2–15 in order. Task 2 is the only payload fix that must land before more UI is stacked on the waive button.
4. Do not publish. Do not commit unless Forest asks in that chat.

## Execution Handoff

Plan saved for a new chat. Recommended start: subagent-driven, one task at a time, Task 1 first. Do not start implementation in the chat that only wrote this plan.
