# ARTEX Pocket — UI Redesign Design Spec

Date: 2026-12-23 · Status: proposed for approval (no implementation yet)
Research: [`docs/RESEARCH-UI-REDESIGN.md`](../../RESEARCH-UI-REDESIGN.md) · Concept board: [`docs/design/ui-redesign/board.png`](../../design/ui-redesign/board.png) · Plan: [`../plans/2026-12-23-artex-pocket-ui-redesign.md`](../plans/2026-12-23-artex-pocket-ui-redesign.md)

## 1. Vision — "OBSIDIAN // COMMAND"

A 320×170 tactical command deck for ARTEX: obsidian layered surfaces, crisp one-pixel borders, a single electric cyan action accent, semantic mint/amber/red/violet status colours, high-definition iconography, compact cards, and a keyboard-first rhythm. Every screen answers three questions in under a second: **where am I, what's happening, what can I do next**. No raw JSON dumps, no dead ends, no ambiguous controls, no silent failures.

Principles:
1. **Hierarchy before decoration** — metric strips, hero cards, tabs, then rows; one primary accent per screen.
2. **Icon + word + colour** — colour is never the only signal (status pills carry icon and label).
3. **Keyboard-first, hinted always** — footer key hints on every page; `F/X/Z/C` arrows, `Enter`, `Esc` short=back/long=quit, per-screen letter shortcuts shown.
4. **Honest states** — loading skeletons, empty states with a concrete next action, inline errors + toast, safe-default confirmations.
5. **Calm density** — 320×170 is precious: 4 px spacing grid, 10/12 px body/value type, ≤ 3 lines per bubble, truncation with detail expansion.
6. **Fast and lean** — target ≤ 35 MB RSS, ≤ 120 LVGL objects per screen, 120–180 ms motion, zero runtime image decoding on device.

## 2. Design tokens

### 2.1 Colour

| Token | Hex | Role |
| --- | --- | --- |
| `bg` | `#070B10` | App background / canvas |
| `surface` | `#0E141B` | Top bar, footer, panels |
| `card` | `#141C25` | List rows, cards, code blocks |
| `raised` | `#1B2631` | Selected/raised controls, chips |
| `border` | `#243240` | 1 px hairlines, idle card strokes |
| `borderStrong` | `#33475A` | Focused/active outlines, dividers |
| `text` | `#E8F1F5` | Primary text |
| `muted` | `#8CA0AE` | Secondary text, labels |
| `dim` | `#5D7180` | Decorative metadata only (never sole status) |
| `cyan` | `#3FE0D0` | Primary action, active tab/row, focus, links |
| `green` | `#5EE6A8` | Success, running, online, low risk |
| `amber` | `#FFC857` | Warning, pending, medium risk, paused |
| `red` | `#FF6B6B` | Danger, failed, denied, critical/high risk |
| `violet` | `#B69CFF` | AI/LLM, tokens, streaming, planner |
| `orange` | `#FF9F5A` | Field/radio tools |
| `overlay` | `#000000` @ 55% | Modal backdrop |

Contrast: text/muted/semantic all ≥ 5.5:1 on card; `dim` below 4.5:1 and restricted to non-essential labels. Selection style: `raised` fill + 1px cyan border + 2px cyan left bar (list) / full border (grid tile). Focus ring: 1px cyan (`borderStrong` when disabled).

### 2.2 Typography

| Style | Font | Size | Usage |
| --- | --- | --- | --- |
| Title | Montserrat Bold | 12 | App bar title, hero title |
| Heading | Montserrat SemiBold | 10 | Card labels, tab labels, section headers |
| Body | Montserrat Regular | 10 | Row titles, descriptions, chat messages |
| Caption | Montserrat Regular | 8–9 | Metadata, timestamps, hints (use sparingly; ≤ 60 chars) |
| Metric | Montserrat Bold | 12–16 | Metric values, risk score |
| Mono | Noto Sans Mono Regular/Medium | 8.5–10 | JSON/code/logs/commands, port/param values |
| Icon | `lv_font_artex_icons_16` / `_20` | 16/20 | Semantic icons; `LV_SYMBOL_*` for generic controls |
| CJK body | Source Han Sans SC 14/16 | 14/16 | ja/zh language mode replaces body/title styles globally |

Line heights: body 11–12 px, captions 9–10 px. Ellipsis (`…`→ use ASCII `...` on Montserrat for glyph safety) via `LV_LABEL_LONG_DOT`; wrapped detail views allow scroll/expand.

### 2.3 Geometry & spacing

- Grid: 4 px base; page padding 6 px; card radius 6 px; chip radius 6 px; pill radius 9 px; hairline 1 px.
- Screen chrome:
  - **AppBar**: y=0..24 (24 px): 14×14 context icon tile at x=6, title at x=26 (max 190 px), right cluster (connection pill, bell badge, clock/battery) right-aligned to x=314.
  - **Content**: y=24..152 (128 px).
  - **Footer hints**: y=152..170 (18 px): keycap chips + labels; 1 px top border; optional 1 px cyan progress line at y=151.
- Row heights: compact card row 26–28 px; metric card 24–30 px; list rows are 26 px by default, 2-line rows 30 px; selected row shows left accent bar + raised fill.
- Hit lines = full row; keyboard focus index separate from scroll offset; visible rows render only.
- Text widths: title ≤ 30 chars at 12 px; row title ≤ 46 chars at 10 px; subtitle ≤ 56 chars at 8.5 px; truncate with `...`.

### 2.4 Motion & feedback

- Selection move: 80 ms border/background crossfade; page push: 140 ms 8 px slide + fade; modal sheet: 160 ms slide-up; toast: 180 ms in / 1.8 s hold / 160 ms out. `ARTEX_POCKET_NO_ANIM=1` (also screenshot harness) renders final state immediately.
- Loading: skeleton bars (static in screenshots); spinner 10 px rotating for live operations; streaming caret blink 500 ms.
- Feedback: success/info/warn/error toast (icon + ≤ 48-char message); action failures also set a persistent inline banner until next interaction.
- Haptics/audio: none required; optional click.wav on selection later (out of scope).

## 3. Iconography

- **Generic controls** — built-in `LV_SYMBOL_*` (63 glyphs already in Montserrat): back/next/up/down, OK/CLOSE/PLUS/MINUS, BELL, WIFI, BATTERY_*, SETTINGS, EDIT, TRASH(not present—use custom), EYE_OPEN/CLOSE, COPY, DOWNLOAD, LIST, FILE, DIRECTORY, HOME, CLOCK? (not present—use text), etc.
- **Domain icons** — Phosphor-Fill subset at 16 px and 20 px (4 bpp, compressed) generated with pinned `lv_font_conv@1.5.3`: dashboard, clipboard/kanban, shield-check, bug, arrows-left-right, chat-teardrop-text, file-text, cpu/sparkle, terminal-window, crosshair, wifi-high, broadcast, radar, bluetooth, camera, cloud-upload, tree-structure, gear, pulse, lock, play/pause/stop, search, filter, warning, clock, trash, retarget/recycle, scope/corners, target, layers, list-checks.
- **Custom SVG marks** — 8–12 pieces in `assets/icons/src/` rendered natively at 24/32/48 px into const C arrays: app mark/logo, empty-state (radar sweep, shield, chat, field), field tool tiles (Wi-Fi, USB monitor, probe, BLE, nmap, captures, sync), and a small 10×10 status dot if desired.
- **Size rules**: 14–16 px in rows/cards; 20 px in metric/tool tiles; 24–32 px in hero/empty states. All icons 1:1 pixel rendered (no scaling of 2x bitmaps). Monochrome icon fonts tint via `lv_obj_set_style_text_color`; hero SVGs use palette hex.
- Icon map header `src/view/icons.h` defines `ICON_*` constants and `icon_font(size)` helper. No raw PUA literals scattered in screens.

## 4. Component library

New reusable widgets under `src/view/widgets/` (each owns creation/update/style only; no business logic):

| Widget | Anatomy | States / keyboard |
| --- | --- | --- |
| `AppBar` | optional back/context icon tile + title + right slot(s): status pill, badge, clock | Rebuild title on page; `Esc` handled by router |
| `KeyHintBar` | keycap chips + labels, right-clipped with `+N` when >3 hints | Contextual per screen/mode |
| `Card` | surface + 1 px border + optional accent bar/left stripe; variant `card`, `raised`, `code`, `hero` | `selected`, `danger`, `muted` |
| `ListRow` | leading icon tile/bar, title + optional subtitle, trailing badge/chevron/action | default, selected (border+bar), disabled, danger; height 26/30 |
| `CardGrid` | 2-column flex-wrap grid of tiles (Home/Field), row-major focus | Up/Down/Left/Right optional; Home uses up/down + Enter |
| `Badge` | pill: icon + text, tone primary/success/warn/error/violet/muted | static; optional dot |
| `RiskGauge` | arc 0–100 + score + level label + risk reasons | colour by `risk_badge_level`; used in approval detail |
| `MetricTile` | label, value, icon/tone | Home/LLM usage/findings stats |
| `TabStrip` | horizontal icon+label tabs with active underline | `Z/C` cycle tabs; `Enter` activates optional; scroll if > width |
| `CodeView` | mono scroll region with optional line-wrap, copy/key hint, truncated footer | Up/Down scroll; body cap 32 KiB; masked headers |
| `TextScroll` | wrapped body scroll with optional title/footer | Up/Down/PgUp/PgDn |
| `ProgressBar` | track + fill + optional percent label | determinate/indeterminate (sync/upload) |
| `EmptyState` | 32 px icon + title + hint + optional action label | action via Enter if callback |
| `Skeleton` | 2–3 placeholder bars | shown while loading (static in screenshots) |
| `ConfirmSheet` | backdrop + sheet: tone icon, title, body, safe default button + destructive action, keys | `Enter`=safe default, `Tab/→` move? Simpler: `d`/`Enter` semantics shown; `Esc` cancel |
| `ToastHost` | top/bottom transient stack (max 2), tone icon + text | Auto-expire; replaced by newer |
| `Stepper` | 4-step progress dots/labels for New Task | current/completed/pending |
| `Stepper`/`FormField` | label + value/placeholder, edit mode cursor, masked dots + eye icon | `Enter` edit, inline edit overlay, `Esc` cancel, chars/backspace |
| `ComposerSheet` | modal bottom sheet: prompt, textarea (multi-line wrap), char counter, send/cancel hints | used for chat/long text/scope/notes |
| `SearchBar` | icon + placeholder/query + clear hint | `f`/`/` focus, inline edit |

All styles are created once in `theme::init()` (or shared style pointers in `Theme`); widgets never allocate unbounded strings; list views render visible rows only.

## 5. Global chrome, navigation & input

- **Navigation stack**: `UiRouter` with typed routes (`Route` struct containing page id + params: task id, finding id, exchange id, etc.) and back stack. `Esc` short pops; long (≥700 ms) exits cleanly (existing app-level listener); actions can `reset_to(Route::Home)`.
- **Modals**: single modal slot stacked over page (ConfirmSheet, ComposerSheet, SessionPicker, TaskPicker, CommandPalette later). While modal open, page shortcuts are disabled; `Esc` closes modal first; `Enter` executes default; destructive confirm requires explicit focus/key (`y`/`Enter` on danger button? design: Enter = safe default, `d` or Right+Enter = destructive; hint bar states keys).
- **Toasts**: `vm_.toast(tone, text)` queue surfaced by `ToastHost`; action notes/errors no longer live in the 10 px status line.
- **Focus model**: each page owns a focus controller (index/scroll/tab); list navigation with `F/X` (up/down) and optional `Z/C`; left/right scroll/cycle tabs; selection animates.
- **KeyHintBar** always present: e.g. Home `[↵] Open [X] Navigate [Esc] Back`; Chat `[↵] Compose [a] Attach [Tab] Sessions [Esc] Back`; Approval `[↵] Deny (safe) [a] Allow [e] Egress [Esc] Back`.
- **Status chrome**: connection dot/pill in AppBar (`ONLINE` green, `SYNC` cyan pulse, `OFFLINE` red, `AUTH` amber); pending approval badge (red pill with count, append bell icon) on AppBar across screens; clock + battery/wifi indicator on Home AppBar (battery via sysfs when available; graceful absence).
- **Accessibility/CJK**: language switch rebuilds theme fonts (Montserrat ↔ Source Han) and rerenders; icon/mono fonts untouched; layout audit in en/ja/zh.

## 6. Screen-by-screen design

Screens in **bold** are new structure; all existing capabilities remain reachable. Layouts are 320×170 (AppBar 24, content 128, footer 18).

### S1 Connect / Onboarding
- Hero brand lockup at top of content: 32 px app mark + `ARTEX POCKET` (16 px) + `TACTICAL COMMAND CLIENT` caption; subtle cyan radar rings behind mark.
- Connection card: server URL field (with protocol check icon), username field; health preview pill (`v0.7.2 · isolated` green / `unreachable` amber / `401` red) updated via public `/api/health`.
- Password field (masked with eye/asterisk toggle), primary `Connect` button (cyan filled), secondary `Check server` row.
- Error card (red border, icon, server error text clipped + scrollable detail); loading spinner on Connect; on success slide to Home.
- First run with saved token skips to Home ("Checking session…" skeleton); logout returns here.

### S2 Home — Command Center
- AppBar: mark icon, `ARTEX POCKET`, right: status pill `ONLINE`, approval badge `● 2`, clock `15:04`.
- Metric strip (3 tiles, 100–102 px × 24 px): `ENGINE` (EXPLORING/IDLE/PAUSED/STALLED, cyan), `TOKENS` today formatted (`1.25M`, violet), `FINDINGS` (`3 open`, green or red if crit/high). Data: `/api/stats`, `/api/tokens/usage`, `/api/exploration/findings/stats`.
- 2-column grid (151×27 tiles): Tasks, Approvals, Findings, Traffic, Chat, Report, LLM & System, Field Tools, Settings (9 tiles, 3 rows visible + scroll). Tile: 17 px icon tile, title 10 Bold, subtitle/counter 8.5 muted, trailing badge/chevron; selected tile cyan border + left bar.
- Optional posture hint line when `/api/target-gate/posture` shows ungated/turbo unfinished tasks: amber chip on Approvals/Tasks tile.
- Empty/offline states: connection banner; tiles still navigate and show their own empty states.

### S3 Tasks + S4 New Task wizard
- **Tasks**: AppBar `Tasks`; stat/filter strip (`ALL · ACTIVE · PAUSED · DONE` chips + `f Filter`); cards 30 px: leading status icon/bar (running cyan pulse, paused amber, failed red, done green), `#id name` (bold), goal summary line, trailing `goals 1/3`, token count, flags chips `TURBO` (red), `GATE`, `Q`, `!`. Empty state: clipboard icon + `No tasks yet` + `n New task`. `n` starts wizard, `r` refresh, `f` filter/search.
- **New Task wizard** (4 steps, top Stepper `Goal → Context → LLM → Safety`):
  1. Goal: multi-line composer sheet, live char count and min-80 validation note; description optional.
  2. Context: timeout preset chips (5m/10m/30m), coverage toggle, task mode; company/source optional later.
  3. LLM: profile cards multi-select with checkboxes and order numbers, active default pre-selected, rotate toggle (default off), links `LLM & System` if none.
  4. Safety: summary card with immutable pills `TURBO OFF` (red/cyan), `TARGET GATE ON`, `COVERAGE ON`; Turbo toggle behind danger confirm sheet (`Enable Turbo? Auto-approves tool calls…`); Target gate toggle behind warning confirm if disabling; `Create task` primary; creation spinner; on success toast + open Task workspace.
- Payload must still emit explicit `turbo:false`, `target_gate:true`, `llm_rotate:false`, `coverage_enabled`; goal min-80 client check matches server.

### S5 Task workspace (tabs)
AppBar: back chevron + task shield icon + `Task #id · name` + right status pill + token count.
Hero card (y=29..67): goal (2 lines), pills `TURBO OFF/ON`, `GATE ON/OFF`, `LLM profile`, `ENGINE`; progress bars `Goals m/t` and `Coverage %`; status line for paused/stalled/queued.
Tab strip (y=72..91): `Activity · Approvals · Findings · Tools · Chat · Report` with icons; active tab cyan underline; `Z/C` switches tabs (wrapping), `1..6` optional direct keys.
Each tab has its own focus/scroll state remembered per task.
- **Activity tab**: timeline cards (26–30 px) with kind icon/tone: planner (violet round), thinking (violet), tool_use (cyan wrench, tool name + arg summary), tool_result (green ok / red error, duration/tokens), worker/result (green/red), user/assistant, system; session chip; relative time; selected row Enter opens detail sheet (full text/code view). Header filter chips `ALL · TOOLS · MODEL · ERRORS`; live SSE dot `LIVE/reconnecting`; auto-follow when at bottom; `s` stream toggle, `r` reload history. Loading skeleton; empty state `Waiting for activity…` with spinner when running.
- **Approvals tab**: section list of this task's pending (cards with risk gauge dot/score, tool, reason summary) + recent decisions; Enter opens Approval detail; actions follow S8.
- **Findings tab**: same design as S9 scoped to task (`GET /api/exploration/findings?task=<id>` array); header stats mini-strip.
- **Tools tab** (level-up hub): grouped card rows:
  - `Goals` (list cards with state pill, `a` add goal via composer sheet `{"text","vulnclass"}`, Enter detail/edit/delete confirm).
  - `Intents` (intent cards: state, goal, worker; `p` pause/resume, `c` cancel confirm with required reason + mode `soft|hard`, `r` rerun/rerun-blocked, `m` message worker composer → `/messages {"message","request_id"}`).
  - `Scope & Egress` (scope rows kind/value/source; add via composer `kind` cycle + value, delete confirm; egress summary pill).
  - `Target Pins` (pins list, revoke confirm).
  - `Rules` (task intercept rules list with enabled toggle, add via composer/cycle fields; read-only global note).
  - `Coverage` (percent bar, frontier items with `w` waive confirm → `/coverage/waive`, coverage graph summary counts).
  - `LLM Chain` (multi-select profiles + active marker + rotate toggle; save PUT `/tasks/{id}/llm`; confirm if changing a running task).
  - `Retarget` (form old_host + new_base_url, confirm; shows updated goal/stale intents result).
  - `Assets & Outcome` (task asset refs from `/tasks/{id}/assets`, `/asset-refs`, `/outcome`, `/llm/resolution` cards read-only).
  - `Delete task` at bottom, danger confirm with delete flags checkboxes (default safe false, delete files toggle; explicit name).
- **Chat tab** = S12 Chat window scoped to task.
- **Report tab** = S13 report viewer.

### S6 Activity (global/task deep link) — covered by S5 tab; kept as standalone route for notifications/deep links with same timeline component.

### S7 Approvals inbox
- AppBar `Approvals` + posture chip (`target gate posture: 0 opt-out`, amber if >0); tab strip `Pending · History · Rules`.
- **Pending**: filter chips `ALL · THIS TASK`; cards 30–32 px: risk gauge dot/score (`HIGH 72` red), tool icon/name, task `#id`, agent, one-line command/url/arg summary, time; selection cyan left bar. `b` enters batch mark mode (checkbox per row, Space toggles, `a` batch allow confirm / `d` batch deny confirm); `r` refresh; Enter opens detail.
- **History**: `/api/intercept/history?page=&size=` list with decision icon/tone (`ALLOWED` green / `DENIED` red), decided_by, tool, timestamp; Enter detail sheet with execution info.
- **Rules**: global rules (or this-task rules) list with enabled toggle, pattern match type, action; read-only detail + optional add (P1).
- Empty states: shield icon `No pending approvals` / `No decisions yet`; polling 10 s; badge count synced to AppBar.
- **S8 Approval detail**: AppBar `Approval #id` + risk pill; card: tool/agent/task, reason, risk reasons chips; left `RiskGauge` (arc + score + level) and right `CodeView` of `tool_input` (mono, masked secrets note, scroll); egress state row (`OFF`, note about Tailscale/LAN scope); action bar chips: `↵ Deny (safe default)`, `a Allow`, `e toggle egress` (changes Allow label to `Allow + egress`), `w Always-allow rule`; each mutating action opens ConfirmSheet; result (egress_granted/egress_error) shown as toast + inline result card then pop to list; 409/error keeps row with inline error banner.

### S9 Findings
- AppBar `Findings`; stats strip from `/api/exploration/findings/stats`: `CRIT n · HIGH n · MED n · LOW n` pills (red/amber/cyan/muted) + total.
- Filter bar: chips for `severity` / `status` / `verification` (cycle via `s/t/v`, shown as active pill), search via `f` (`q`), view toggle `l/g/a` = List / Groups / Asset tree (`/findings/groups`, `/findings/asset-tree`).
- List rows 30 px: severity bar/icon + name (bold), status pill, verification icon, vulnclass/asset, task `#id`; Enter detail; `x` export sheet (format md-single/csv/json/md-zip, scope filtered/all; writes to exports dir + toast path).
- **Finding detail**: AppBar `Finding #id`; hero card: severity/status/report_state/verification/POE/confidence pills + title; body sections in cards: Summary, Description, Evidence (parsed JSON entries as cards/quotes), Assets/Task, Traffic bindings (list from `/traffic`, Enter binding → body viewer CodeView request/response with offsets/truncation; masked), Lineage (`l` → list of node names), Retests. Actions: `s` status cycle, `p` report_state cycle, `v` severity cycle, `r` retest notes composer → `/retests {"notes"}`, `d` deepen composer → `/deepen {"description"}`, `x` delete confirm, `e` export sheet.
- Empty state: radar/bug icon + `No findings yet` + task hint; loading skeleton.

### S10 Traffic
- AppBar `Traffic`; filter bar: host chip (`h` edit or host picker from `/traffic/hosts`), method cycle (`m`), status cycle (`t`), search (`f`), page indicator; list rows 28 px: method pill (GET cyan, POST violet, PUT amber, DELETE red), status code (2xx green/3xx cyan/4xx amber/5xx red), host/path, time; Enter exchange detail; `n/p` paging; `x` HAR export; `r` refresh.
- **Exchange detail** with `Request · Response` tab strip (`Z/C`): meta row method/URL/status; headers CodeView (masked Authorization/Cookie etc with lock icon note); body CodeView (32 KiB cap + `truncated, fetch offset` hint); actions `r` replay confirm → `/traffic/replay {"id"}`, `x` export HAR, Esc back.
- Empty/disabled states: when traffic disabled (`/api/settings traffic_capture=false` or `/api/stats traffic_enabled=false`), empty card explains how to enable in settings.

### S11 Report
- AppBar `Report #task`; displayed text from `GET /api/report?task=` with markdown-aware styling: H1 14 Bold cyan underline, H2 12 Bold, bullets with icon, code blocks monospace card, severity callouts; wrapped scroll; `s` save to `exports/report-task-<id>-<ts>.md` (toast), `r` refresh, `e` export findings sheet (md/csv/json); loading skeleton while fetching (2 MiB cap); empty state `No report yet` + `r`.

### S12 Chat window (proper chat)
Layout: AppBar `Chat · Task #id` with chat icon + agent status pill (`READY` green, `THINKING` violet with spinner, `BUSY` amber, `OFFLINE` red) + session label. Composer is a real chat input, not a text dump.
- **Transcript** (scrollable cards, bottom auto-follow when at bottom; max 60 bubbles/200 entries ring):
  - **Agent bubble** (left): 13 px violet bot avatar tile, header `MAIN AGENT · HH:MM` + optional session title, body text (10 px wrap, collapsed to 3 lines with `Enter` expand/detail), collapsed step chip `3 steps · 2 tools ▾` that expands inline (step cards: thinking/tool/tool result with icons/tones), streaming caret + `generating...` when live, attachment chips.
  - **User bubble** (right, cyan-tinted card): header `YOU · HH:MM`, body, attachment chips; optimistic append on send; failed send shows red border + `not delivered` + retry hint.
  - **System/event rows**: centered dim pill (`Task paused`, `Approval denied`, `Chat stopped`), not bubbles.
  - **Error bubble**: red-bordered card with error icon + server message (409/500) + retry hint.
  - Long text/code in bubbles: monospace block with truncation + Enter opens full TextScroll/CodeView.
- **Quick prompt chips** above composer (3): `Summarize`, `Blockers?`, `Next steps`; `q` cycles focus, Enter inserts prompt into composer (does not auto-send).
- **Composer bar** (bottom 18 px): rounded field with cursor/placeholder `Message main agent…` + send icon; Enter or `i` opens **ComposerSheet** (2-line text area, char count, `Enter` send, `Esc` cancel, Backspace/typing, optional attachment line `a Attach capture`). While chat busy: send becomes `Stop` (Enter in sheet disabled for new send or shows stop control `s`); `/tasks/{id}/chat/stop` called from `s` or Stop action.
- **Sessions**: `Tab` opens SessionPicker sheet listing `/api/exploration/main-sessions?task=` (current highlighted; Enter switches transcript source; `n` new session via `/main-session/new?task=` confirm; toast). Transcript for session is composed from activity (`session=main` / chat kinds) + local optimistic user lines; server activity is source of truth.
- **Attachments**: `a` opens capture picker (manifest captures) → uploads via `POST /api/chat/upload?scope=task&id=<task>` multipart, then sends chat message with attachment array; progress toast; failure keeps attachment local.
- **Streaming/tool steps**: SSE activity events update transcript live; `LIVE` dot; reconnect status in AppBar; `r` reload history; chat works while task paused (per API).

### S13 LLM & System hub
- **LLM hub**: AppBar `LLM` + tab strip `Profiles · Pool · Usage · Records`.
  - Profiles: cards 30–32 px: active star/check icon (cyan), name bold, model · ctxK · effort/thinking chips, `excluded` pill; Enter → set active confirm; `r` reset breaker confirm; `e` edit profile sheet (name/model/base_url/ctx/effort/streaming; api_key blank = keep existing; save POST `/api/llm/profiles`); `o` refresh.
  - Pool: chain cards showing order/priority, exclude/bind fallback, enabled state; reset breaker per profile; explanation note.
  - Usage: `/api/tokens/usage` cards: total input/output/cache tokens, per-profile bar rows (custom drawn bars), daily spark bars (last 7 days).
  - Records: `/api/llm/records?limit=50` rows with status icon/colour (ok green, error red), model/profile, latency/tokens, worker/task, time; Enter detail (error text CodeView); retry policy card from `/api/llm/retry-policy`.
- **System hub**: AppBar `System` + tabs `Health · Skills · MCP · Logs · Audit`.
  - Health: ok/version/isolation pill cards, engine mode, asset counts, traffic count.
  - Skills: list with rea highlighted; detail shows files list (`/api/skills/{name}/files`).
  - MCP: servers list, tools count, detail (`/api/mcp/{id}/tools`).
  - Logs: `/api/logs?limit=50` rows with level chips (INFO/WARN/ERROR colour), mono message wrap, `f` filter text, Enter detail; refresh.
  - Audit: `/api/audit` rows (actor/action/time) read-only.
- Loading/empty/error cards per tab.

### S14 Settings
Grouped cards:
- **Connection**: server URL, username, health pill, `Check server`, `Change password` composer (calls `/api/auth/change-password`? optional P1; if not implemented show note), `Logout` danger confirm (POST logout, clears token, confirm sheet).
- **Display**: language cycle `EN/JA/ZH` (immediate theme+font rebuild), brightness cycle (apply sysfs backlight when available; store setting), animations toggle (writes env? runtime flag).
- **Field**: authorization ack toggle with shield icon + explanation; selected monitor interface info.
- **Data**: exports/captures size + free space, prune captures confirm, clear cache.
- **About**: version, license AGPL-3.0-only, ThreatMatrix/cJSON/LVGL/Phosphor/Noto attributions, build info, `Show licenses` scroll.
- Footer hints; inline saved toast.

### S15 Field mode
- **Field home**: AppBar `Field` + authorization pill (`ACK` green / `NOT ACK` amber → Settings or inline ack confirm); 2-column tool grid (151×27): Wi-Fi Scan, Monitor/Packet, Probe Sniffer, BLE Scan, nmap, Captures (pending count badge), Sync Queue, Authorization toggle; each tile icon (orange/cyan tones) + state subtitle (`idle`, `capturing wlan1`, `9 nets`). Authorization modal (shield icon, text, `I confirm authorization` primary, Cancel) before first active tool; persisted ack.
- **Wi-Fi scan**: HUD header card (wlan0 managed · scanning spinner), result rows with signal bars (RSSI → 4 bars), SSID/BSSID, channel, security pill (open/WPA2/WPA3/WPS); Enter detail; export CSV + toast; empty state.
- **Monitor / Packet capture**: big state card (iface `wlan1`, USB, type monitor/status), channel chip + hop info, pcap path/size, frames summary bar row (mgmt/data/ctrl) + counters (probe/beacon/deauth/assoc), big Start/Stop primary (`Enter`); live 1 s refresh; Stop restores managed + toast; error card if no USB adapter or no ack.
- **Probe sniffer**: live probe list (SSID, source, RSSI bars), count header, CSV export on stop; same monitor start/stop lifecycle.
- **BLE scan**: scanning HUD, device cards (name/unnamed, MAC, RSSI, flags/type), CSV export.
- **nmap**: target form field (validated), preset chips (top100/full/ping), run progress; result host cards with open-port pills (`80/http`); export XML/CSV; error card; validation rejects shell chars inline.
- **Captures library**: rows from manifest: category icon, filename, size, `pending/synced` badge, task ref; Enter actions sheet (Upload/Sync, Delete confirm, Show path); free-space header; `p` prune old confirm; empty state.
- **Sync**: capture picker card → task picker (from cached tasks) → options (`Send chat analysis` on, `Push scan assets/scope` when nmap/wifi data present) → progress bar + stage text (`uploading 62%`, `requesting analysis`) → result card (attachment path/chat ok or 409 explanation, synced state kept per partial-success rule). Offline: queued row stays `pending` with retry hint; retry when back online.
- Reuse existing platform modules; no shell; monitor only USB adapter; restore managed on stop/pop/long-Esc/SIGTERM.

### S16 Modals, overlays, shared states
- **ConfirmSheet** variants: `danger` (delete/deny/turbo-on/disable gate), `warn`, `info`; title + body + safe default + destructive; Enter=safe default (Cancel/Deny), `d` or Right then Enter = destructive (hints shown); for Approve: `Enter`=Deny (safe), `a`=Allow, `e`=egress, `w`=rule.
- **ComposerSheet**: multiline text/edit forms (new goal, chat message, retest notes, deepen, scope, filters, retarget fields); masked field mode; char counter; Enter submit (except multi-line chat: Enter sends), Esc cancel.
- **ToastHost** + inline error banner; **Skeleton**; **EmptyState**; **Scroll indicators** (thin 2 px bar on right).
- **Help overlay** (`?`): page-specific shortcuts + key legend; **Command palette** (P1): `TAB` on Home quick-jump to Tasks/Approvals/Chat/Field + recent tasks.

## 7. Missing features to add (prioritized)

**P0 (part of this redesign):** Command Center metrics (stats/tokens/findings/posture); task workspace tabs with Goals CRUD, Intents control/rerun/messages, Scope/egress, Target pins, Rules, Coverage/frontier/waive, LLM chain editor, Retarget, Assets/outcome; Approvals Inbox (pending/history/rules/posture, batch, risk gauge); Findings stats/groups/asset-tree/export/retest/lineage/bindings; Traffic hosts/filters/request-response tabs/replay/HAR; proper Chat window (bubbles, streaming, sessions, composer sheet, attachments, quick prompts); LLM hub (profiles/pool/usage/records/retry policy); System hub (health/skills/MCP/logs/audit); Field HUD/library/sync queue/authorization modal; loading/empty/error/toast/skeleton; icon system.

**P1:** Workspace file browser (`/api/workspace/list|read|download|upload`), traffic manual import/ingest (`/api/traffic/import/har`, `/ingest`), task rules create/edit forms, global intercept rules create/toggle, command palette/search, notification center read-only, audit detail, prompt/agent read-only views, task templates/categories in New Task, token daily sparkline chart polish.

**P2 (deferred, documented):** Companies/assets browser, chat bridges, notify channel editor, traffic hooks/rewrite rule editor, shared browser, Ghidra/JEPA/dreamer status, traffic retention controls, skill editor, proxy pool.

## 8. Architecture & implementation shape

- Split `src/view/ui.cpp` (2,335 lines) into focused modules:
  - `src/view/theme.{h,cpp}` — tokens, shared LVGL styles, font selection, animation flag, icon helpers.
  - `src/view/widgets/*.{h,cpp}` — component library listed in §4.
  - `src/view/screens/*.{h,cpp}` — one screen/controller per §6 (connect, home, tasks, task_new, task_workspace, activity, approvals, approval_detail, findings, finding_detail, traffic, traffic_detail, chat, report, llm, system, settings, field_home, field_tool, field_sync).
  - `src/view/ui.{h,cpp}` — `Ui` router/controller (~450 lines): state stack, input routing, global shortcuts, modal/toast dispatch, screenshot `goto_view(name)` mapping.
  - `src/model/{ui_format,dashboard_model,task_workspace,chat_transcript,field_ui_model}.{h,cpp}` — pure formatting/reducers, host-tested.
  - `AppViewModel` extended with typed state/actions for new endpoints (reuse `request()`).
- **Rendering rules:** visible rows only; no rebuilding on each key if only focus changes (update styles in place where practical, full rerender acceptable with ≤120 objects); shared styles; bounded strings (truncate/cap); scroll geometry tracked.
- **Assets pipeline:** `assets/icons/src/*.svg` + `scripts/gen_icons.py` (rsvg-convert → LVGL C arrays) and `scripts/gen_icon_font.sh` (lv_font_conv 1.5.3 inverse for Phosphor subset + Noto Sans Mono 10/12); generated files under `src/assets/icons/` and `src/assets/fonts/`, committed, pinned versions; attribution in NOTICE/licenses.
- **Testing:** host unit tests for new models/reducers/formatting; existing 97 tests stay green; screenshot harness views list extended (all screens + modal/sheet variants) with exact 320×170; **layout audit** in screenshot mode walks LVGL tree per screen and fails on overflow/clipping; assert every screen renders in en/ja/zh; device verification on FogoPuter (fb capture, RSS, keyboard drive via uinput, field hardware checks); prepublish check; update README/PUBLISH/evidence.
- **Performance budgets:** RSS ≤ 35 MB steady (hard ceiling 80 MB); startup ≤ 1.5 s to first usable frame; ≤ 120 LVGL objects/screen; selection animation ≤ 180 ms; no runtime PNG/JPEG decode on device; no per-frame allocations; network unchanged.

## 9. Decisions locked by default (override by user if desired)

1. **Theme:** Obsidian // Command dark palette above (cyan primary). No light theme in this pass.
2. **Icon system:** LVGL symbols + Phosphor-Fill subset icon fonts (16/20) + custom SVG hero marks; no full icon raster set.
3. **Monospace:** vendor Noto Sans Mono subset 10/12 for code/JSON/logs/params.
4. **Home:** metric strip + 2-column tile grid (not a long menu).
5. **Task detail:** tabbed workspace (Activity/Approvals/Findings/Tools/Chat/Report).
6. **Chat:** real bubble transcript + composer sheet + quick prompts + sessions + attachments.
7. **New features in-scope:** P0 list in §7; P1/P2 deferred.
8. **Safety invariants unchanged:** explicit `turbo:false` / `target_gate:true`; Deny safe default; destructive confirms; no secrets on screen/logs; token 0600; password never stored; field monitor only USB adapter and restore managed on stop/exit/SIGTERM.
