# ARTEX Pocket — UI/UX Redesign Research

Date: 2026-12-23 · Scope: full visual/UX redo of the Cardputer Zero app, plus level-up features grounded in ARTEX v0.7.2 APIs.
Evidence: current source + screenshots, live FogoPuter device captures, `/data/artex` server source + live API probes, LVGL 9.5 config, CPZ hardware reference. Concept board: [`docs/design/ui-redesign/board.png`](design/ui-redesign/board.png).

> Nothing in this document is implemented yet. It is the research base for
> [`superpowers/specs/2026-12-23-artex-pocket-ui-redesign-design.md`](superpowers/specs/2026-12-23-artex-pocket-ui-redesign-design.md)
> and [`superpowers/plans/2026-12-23-artex-pocket-ui-redesign.md`](superpowers/plans/2026-12-23-artex-pocket-ui-redesign.md).

---

## 1. Current UI audit (baseline)

| Area | Current state |
| --- | --- |
| Code shape | Monolithic `src/view/ui.cpp` (2,335 lines): 25 `Page` enum values, 77 `rows.push_back` labels, screen rendering and actions interleaved; inline colour constants (`kBg`, `kSurface`, `kAccent`, `kWarn`, `kErr`, `kSelected`) |
| Visual language | Flat dark surface, ASCII `>` selection marker, single-weight Montserrat 10/12/14, no icons, no images, no cards, no motion, no status pills |
| Chrome | 14px title at x=4, status line y=17, content y=30 h=122, footer y=154; list header consumes 0/13/26px; rows 14/15px |
| Density | Up to 7–8 list rows; long text pages dump raw JSON verbatim (`Goals`, `Intents`, `Scope`, `MCP`, `Logs`, `skills`) |
| Chat | Plain text scroll of `[you]` / `[agent]` lines; composer is a bottom overlay with a single-line input; no bubbles, timestamps, step grouping, streaming indicator, sessions UI, attachments, or quick prompts |
| Approvals | Flat list; detail is a text scroll with key shortcuts (`Enter=Deny a=Allow e=egress w=rule`), no risk gauge, no history/rules, no batch selection |
| Findings | Flat list with cycle filters (`s/t/v`), raw JSON evidence, no stats strip, no grouping/asset tree, no export picker |
| Traffic | Flat list, exchange detail raw header/body text (masked), replay/HAR. No host chips or request/response tabs |
| LLM/System | Lists only; no pool visual, usage/tokens, records, retry policy, skills detail, audit |
| Field | Text-dump HUD (status/result/lines); no live gauges/bar rows, capture library cards, task picker sheet, progress bar, or authorization modal |
| States | Error only in status line; no skeletons, empty-state illustrations, toast stack, scroll indicators, loading spinners, or focus-ring design |
| Verification | 24 screenshot views + 4 store shots; live device verified (dashboard, tasks, task detail, SSE activity, approval deny, Wi-Fi scan, monitor capture, nmap, sync upload; RSS 14.7–15.5 MB) |

### Form / device constraints that drive the design

- Display **320×170**, RGB565 (16 bpp), stride 640, panel `panel-mipi-dbid`, `/dev/fb0` on FogoPuter; framebuffer capture decoded as `rgb565le`.
- SoC quad Cortex-A53 1 GHz, 512 MB RAM, ~350 MB usable. App RSS baseline 14.7–15.5 MB; target ≤ 35 MB after redesign, hard ceiling 80 MB.
- **No touchscreen.** Input is the TCA8418 keyboard via evdev. Mapping in `src/platform/linux_input.cpp` (ThreatMatrix pattern): `F/X/Z/C` = Up/Down/Left/Right outside text entry; `Enter`, `Esc` (short = back, long ≥700 ms = quit), arrows, printable ASCII via the CPZ keymap. App must be fully driveable with arrows/Enter/Esc plus per-screen letter shortcuts.
- APPLaunch owns `/dev/fb0`; manual captures require stopping the user unit `APPLaunch.service` and restarting it afterwards.
- CJK: built-in Source Han Sans SC 14/16 enabled; switching language must rebuild/restyle labels (no mixed fonts).
- APPLaunch contract unchanged: `Terminal=false`, `Icon=share/images/artex-pocket.png`, binary `/usr/bin/artex-pocket`.

---

## 2. LVGL 9.5 and asset capabilities (what we can use)

Checked `src/config/lv_conf_desktop.h` and `lv_conf_cm0.h` + LVGL source + host tools.

| Capability | Status | Use in redesign |
| --- | --- | --- |
| Flex / Grid | `LV_USE_FLEX 1`, `LV_USE_GRID 1` (both targets) | Card grids, chips, toolbars |
| Images / PNG | `LV_USE_IMAGE 1`, `LV_USE_LIBPNG 1`, `LV_USE_FS_STDIO 1` | Hero art and optional PNG assets; prefer compiled C arrays for predictability and no runtime decode cost |
| Fonts | Montserrat 8–48, Source Han CJK 14/16, `LV_USE_FREETYPE 1`, `TINY_TTF 0` | Keep embedded C fonts; FreeType available fallback only |
| Snapshot | `LV_USE_SNAPSHOT 1` | Test/screenshot tooling only |
| Animations | LVGL 9.5 animation engine enabled | 120–180 ms slide/fade/highlight; global `ARTEX_POCKET_NO_ANIM=1` for screenshots |
| Built-in symbols | **63 `LV_SYMBOL_*` glyphs** already inside Montserrat fonts (OK/CLOSE/BELL/WIFI/BATTERY/EDIT/SETTINGS/EYE/SHIELD-ish subset, chevrons, arrows…) | Zero-cost icons for common controls |
| Phosphor-Fill TTF | Bundled in `assets/fonts/Phosphor-Fill.ttf`; **118 glyphs** at PUA `U+E000..U+E0EA` (even codepoints); family `Phosphor-Fill`; MIT-licensed icons | Subset via `lv_font_conv` into `lv_font_artex_icons_16` / `_20` for domain icons |
| `lv_font_conv` | `npx lv_font_conv` **1.5.3** available; supports `--format lvgl`, `--size`, `--bpp`, `--symbols`, `--range`, `--no-compress`, `--lv-font-name`, `--lv-fallback` | Icon font + mono font generation (pin 1.5.3, output committed) |
| Raster tools | `rsvg-convert`, ImageMagick (`convert`/`magick`) available | Render custom SVG icons/hero art to pixel-perfect sizes; generate launcher icon |
| Monospace | No mono font in app today; host has Noto Sans Mono & JetBrains Mono (OFL) | Vendor **Noto Sans Mono Regular** (OFL) subset 10/12 px for code/JSON/logs/params |
| FontTools | Not installed in host Python | Not needed: `lv_font_conv` can dump/convert; alternative `pip install fonttools` in a mise venv if glyph-name mapping needed |

### Asset strategy

- **Icons:** hybrid.
  1. Built-in `LV_SYMBOL_*` for generic controls (chevrons, close, ok, bell, wifi, battery, settings, edit, eye, copy, download, list).
  2. **Phosphor-Fill subset** via `lv_font_conv` at 16 px and 20 px, 4 bpp, compressed, generated C font files. Need semantic glyphs not in LVGL symbols: shield-check, radar, bug, arrows-left-right, chat, file-text, cpu, crosshair, broadcast, camera, cloud-upload, tree-structure, terminal-window, gear, pulse, etc. Extract `glyph-name → codepoint` once into `src/view/icons.h` (generate with a small script using `lv_font_conv --format dump` or fontTools in a temp venv). No runtime decoding, crisp at 1:1 pixel grid.
  3. **Custom SVG hero/mark icons** (app mark, empty-state radar/terminal/shield, field tool tiles) rendered at native sizes (24/32/48 px) with `rsvg-convert` and compiled to LVGL `RGB565A8` C arrays in `src/assets/icons/`. Source SVGs committed; deterministic generator script.
- **Launcher icon:** keep 256×256 PNG pipeline; optionally refresh mark in the redesign.
- **Memory:** icon-font glyphs add only flash (tens of KB); small const image C arrays are flash-resident; LVGL image cache left minimal. No full-screen PNG decoding on device.

### Palette contrast (WCAG computed, candidate palette)

`bg #070B10`, `surf #0E141B`, `card #141C25`, `raised #1B2631`; text `#E8F1F5`; muted `#8CA0AE`; dim `#5D7180`; cyan `#3FE0D0`; green `#5EE6A8`; amber `#FFC857`; red `#FF6B6B`; violet `#B69CFF`.

| Foreground | on bg | on surf | on card | on raised |
| --- | ---: | ---: | ---: | ---: |
| text | 17.2 | 16.2 | 15.0 | 13.4 |
| muted | 7.3 | 6.8 | 6.3 | 5.7 |
| dim | 3.9 | 3.7 | 3.4 | 3.0 |
| cyan | 12.0 | 11.3 | 10.5 | 9.3 |
| green | 12.6 | 11.8 | 10.9 | 9.8 |
| amber | 12.8 | 12.0 | 11.2 | 10.0 |
| red | 7.1 | 6.7 | 6.2 | 5.5 |
| violet | 8.6 | 8.1 | 7.5 | 6.7 |

`dim` is below 4.5:1 — use only for decorative metadata ≥9px with an accompanying label/icon, never for primary status. Body/status text uses text/muted and semantic colours (all ≥5.5:1). RGB565 quantization: candidate pairs remain distinct (surface steps ~8–10 levels apart); verify on panel capture.

---

## 3. ARTEX v0.7.2 API gap analysis (level-up opportunities)

Live probes + `/data/artex` handlers on 2026-12-23.

### Verified response shapes

| Endpoint | Shape (abridged, observed) |
| --- | --- |
| `GET /api/stats` | `{"engine_mode":"idle","llm_configured":true,"traffic":1,"traffic_enabled":true,"assets":4,"asset_counts":{"endpoint":1,"ip":1,"root_domain":1,"service":1}}` (per-task `?task=<id>` adds `exploration`, running/paused/stalled/heartbeat/goals/tokens) |
| `GET /api/exploration/findings/stats` | `{"total":0,"pending":0,"submitted":0,"accepted":0,"critical":0,"high":0,"medium":0,"low":0,"vulnclasses":[],"tasks":[]}` |
| `GET /api/tokens/usage` | `{"by_profile":[{"profile_name","calls","tasks","input_tokens","output_tokens","cache_read_tokens","cache_write_tokens"}],"daily":[{"profile_name","date","input_tokens",...}]}` |
| `GET /api/llm/records?limit=N` | `{"records":[{"id","ts","model","profile_name","session_id","task_id","worker","latency_ms","input_tokens","output_tokens","cache_read","cache_write","status","error"}]}` |
| `GET /api/llm/retry-policy` | `{"connect","empty","stream","breaker","intent"} → {attempts, interval_ms}` |
| `GET /api/target-gate/posture` | `{"ungated_unfinished_tasks":0,"explicit_opt_out_tasks":0,"turbo_unfinished_tasks":0,"observed_at":...}` |
| `GET /api/exploration/findings/groups` | `{"finding_total":0,"items":[],"page":1,"page_size":10,"total":0}` |
| `GET /api/exploration/findings/asset-tree` | `{"nodes":[],"finding_total":0,"truncated":false}` |
| `GET /api/settings` | full settings map (traffic_capture, llm_record, noise_profile, workers, retention…) |
| `GET /api/tasks/{id}/scope` | `{"egress":[{"kind","value"}],"scope":[{"id","task_id","kind","net","source","reason","approved_by_operator"}]}` |

### Missing in the current CPZ UI (high-value)

| Area | Available API | Current CPZ UI | Opportunity |
| --- | --- | --- | --- |
| Command center | `/api/stats`, `/api/tokens/usage`, `/api/exploration/findings/stats`, `/api/target-gate/posture`, `/api/health` | Home menu with counts only | Status strip (engine/online, tokens today, findings, pending), metric tiles, 2-col action cards |
| Task workspace tabs | `/api/tasks/{id}` + `/goals`, `/intents`, `/scope`, `/target-pins`, `/intercept-rules`, `/coverage`, `/coverage/frontier`, `/assets`, `/outcome`, `/llm/resolution` | Raw text pages; **no UI** for LLM chain edit, retarget, task rules, coverage waive, assets/outcome, intent control | Tabbed task workspace: Overview · Activity · Approvals · Findings · Tools · Chat · Report; Tools hub with typed editors |
| Goals | `POST /api/tasks/{id}/goals {"text","vulnclass"}`; `PATCH/DELETE .../goals/{gid}` | View-only raw JSON | Goals list with add/edit/delete, source/vulnclass chips |
| Intents | `POST /api/tasks/{id}/intents/{iid}/control {"action":"pause|resume|cancel","reason","mode":"soft|hard"}`; `/rerun`; `/intents/rerun-blocked`; `.../messages {"message","request_id"}` | View-only raw JSON | Intent cards with status pills, pause/resume/cancel, rerun, rerun-blocked, message worker |
| Retarget | `POST /api/tasks/{id}/retarget {"old_host","new_base_url"}` | **Not exposed** | Tools → Retarget form with confirm |
| Task LLM chain | `PUT /api/tasks/{id}/llm {"llm_profile_ids", "active_llm_profile_id", "llm_rotate"}` | ViewModel method exists, **no UI** | Tools → LLM chain picker (multi-select, rotate, active) |
| Task rules / pins | `/api/tasks/{id}/intercept-rules` (+create/update/delete/toggle), `/api/tasks/{id}/target-pins` (+revoke) | Pins list raw; rules **not exposed** | Tools → Rules (list/toggle/add) and Pins (revoke confirm) |
| Coverage | `/api/tasks/{id}/coverage`, `/coverage-graph`, `/coverage/frontier`, `POST .../coverage/waive` | Raw JSON | Coverage gauge + frontier list + waive action |
| Approvals inbox | `/api/intercept/pending`, `/api/intercept/history`, `/api/intercept/rules` (+CRUD), `/api/target-gate/posture`, batch-decide, always-allow | Pending list + detail; history/rules/posture missing | Segmented Inbox (Pending/History/Rules), risk gauge, batch select, posture banner |
| Findings | `/findings/stats`, `/findings/groups`, `/findings/asset-tree`, `/lineage`, `/traffic` bindings + body, `/retests`, `/deepen`, `/export?format=md-single|csv|json|md-zip&scope=...` | Basic list/detail; groups/tree/stats missing; export hard-coded md-single | Stats strip, filter chips, list/groups/tree toggle, evidence cards, bindings body viewer, export sheet |
| Traffic | `/api/traffic?page&size&host&method&q&status`, `/traffic/hosts`, `/traffic/exchange`, `/traffic/replay`, `/traffic/export/har`, `/traffic/import/har`, `/traffic/ingest` | Basic list/detail; no host chips, no import/ingest UI | Host filter chips, Request/Response tabs, code view, replay confirm, HAR export, optional ingest |
| Chat | `POST /api/chat?task=`, `/chat/status`, `/chat/stop`, `/exploration/main-sessions`, `/main-session/new`, `/chat/upload` (multipart), activity/SSE steps | Plain text log; single-line input; no sessions/attachments/quick prompts | Proper chat window: bubbles, steps, streaming, composer sheet, sessions, attachments, quick prompts |
| LLM hub | `/llm/profiles`, `/llm/pool`, `/llm/pool/reset`, `/llm/profiles/active`, `/llm/records`, `/tokens/usage`, `/llm/retry-policy` | Simple profiles list; no records/usage/policy | Profile cards, pool chain, active star, reset breaker, usage bars, records list |
| System | `/skills`, `/mcp`, `/mcp/{id}/tools`, `/logs?limit`, `/audit`, `/commands`, `/task-categories`, `/task-templates` | Raw JSON skills/mcp/logs; no audit | Tabbed hub; logs with level chips/search; skills/MCP detail; audit list |
| Workspace | `/workspace/list`, `/read`, `/download`, `/upload`, `/write`, `/mkdir`, `/delete` | Not exposed | P2: read-only file browser + download captures; upload last capture |
| Field UI | Existing platform/tools + `/api/assets`, `/tasks/{id}/scope`, `/traffic/ingest`, `/chat/upload` + chat | Text-dump HUD; capture library bare; assets push button present; no traffic ingest | Tool tiles, live HUD, signal bars, port pills, capture cards, sync queue/progress, authorization modal |
| Settings | `/api/settings`, `/api/auth/change-password`, `/api/logout`, `/api/me` | Basic URL/user/language/brightness/ack/about/logout | Grouped settings cards, health preview, password/logout confirms, data usage |

### Endpoint/UX gotchas to encode in the redesign

- Activity DTO uses `seq`, `worker`, `summary`, `tool` (not `id/session/text`) — activity model already normalized; chat reducer must map these shapes.
- `POST /api/assets` returns `{results, errors}`; `POST /api/chat` can return 409 when the main agent is busy (capture uploaded but chat failed — keep synced state + clear message).
- ARTEX v0.7.2 has **no chunked upload API**; uploads are multipart `POST /api/chat/upload?scope=task&id=<id>` field `file`, returning `{attachments:[{name,path,size,abs}]}`.
- Findings global list uses `task_id=` filter; `task=<id>` switches to task-node array.
- Goal text has a minimum length check in task creation (≥80 chars) — wizard should validate client-side too.
- `turbo` defaults ON server-side when omitted; every CPZ create/confirm screen must show/emit explicit `turbo:false` and `target_gate:true`.
- `llm_rotate`/pool chain: prefer explicit chain, `llm_rotate:false` by default.

---

## 4. Risks and research conclusions

1. **Object count / memory is the main risk.** A card UI triples LVGL objects per screen. Mitigation: strict widget count budgets, visible-row rendering, style objects shared via theme, no runtime PNG decoding, measure RSS/start-up on FogoPuter; hard target ≤35 MB.
2. **Keyboard-only UX must stay deterministic.** Grid navigation, tab switching (`Z/C`), modal stack, composer mode, and global shortcuts need one input router and on-screen hints on every page; never hide actions behind undiscoverable keys.
3. **16-bit colour & 320×170 legibility.** Use fewer, stronger surface steps; 1px borders; 10/12px body; icon-led hierarchy; avoid low-contrast `dim` for status. Capture on device to verify RGB565 quantization.
4. **CJK icons/fonts.** Switching language must swap fonts for all labels immediately; icons/mono fonts are language-neutral; layout audit runs in en/ja/zh.
5. **No runtime image decode path on device.** Use generated C arrays/icon font; keep source SVGs/scripts and pinned `lv_font_conv`/`rsvg-convert` versions for reproducible builds.
6. **Feature scope creep.** P0 covers every existing screen redesigned + the high-value API surfaces (workspace tabs, approvals inbox, findings stats/groups, chat window, LLM/System hubs, field HUD). P1/P2 items (workspace browser, traffic ingest, notifications/companies, hooks) are explicitly deferred with API notes.

**Conclusion:** the app's information architecture is sound but the presentation layer is a text prototype. A token/icon/component-driven design system, tabbed task workspace, proper chat window, inbox-style approvals, stats-led findings/LLM/system hubs, and HUD-style field tools will make it look and feel like a flagship tactical client — without changing safety invariants or server contracts.
