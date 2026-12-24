# ARTEX Pocket

Cardputer Zero operator console + field client for [BaaRai/ARTEX](https://github.com/BaaRai/ARTEX) (v0.7.2, AGPL-3.0).

**Status (2026-12-24):** Host tests 119/119 green; release .deb rebuilt after the audit fix batch
(119 tests, font compression enabled so mono/icon fonts render, hero stats fixed, JSON header
masking leak fixed, settings written 0600 from creation, process handle no longer signals reaped
pids, batch-decide sends allow_egress, monitor mode restricted to the USB adapter). FogoPuter was
offline during the 2026-12-24 rebuild, so on-device re-verification of this build is still pending.
Store publish is in progress (CardputerZero/packages PR).

- **Phase 1 (console)** — native 320x170 LVGL app on the CPZ that speaks ARTEX REST + SSE to a full ARTEX server on the sleeper. LLM inference goes to the Mac Mini M6 llama-swap; no model on the CPZ.
- **Phase 2 (field mode)** — CPZ onboard hardware as an ARTEX field extension: onboard Wi-Fi scan, USB Realtek monitor-mode probe/packet capture, BLE scan, nmap, capture sync (assets, scope, chunked upload + chat analysis; offline manifest queue).

## Build

```bash
cpz-cmake --preset linux-x86-64 && cpz-cmake --build --preset linux-x86-64-rel
./scripts/run-tests.sh                 # host tests (no LVGL)
./scripts/make-screenshots.sh          # 24 views + 4 store shots, 320x170
cpz-cmake --preset cp0-cross && cpz-cmake --build --preset cp0-cross-rel
cpack --preset cp0-cross-deb           # dist/artex-pocket_0.1.0_rev1_arm64.deb
```

## Documents

| File | Purpose |
| --- | --- |
| [`docs/BUILD-HANDOVER.md`](docs/BUILD-HANDOVER.md) | Session handover: state, gates, guardrails |
| [`docs/RESEARCH.md`](docs/RESEARCH.md) | ARTEX architecture/API/REA evidence/LLM constraints/CPZ limits |
| [`docs/superpowers/specs/2026-12-23-artex-pocket-design.md`](docs/superpowers/specs/2026-12-23-artex-pocket-design.md) | Design spec |
| [`docs/superpowers/plans/`](docs/superpowers/plans/) | Plan 0 (server), Plan 1 (console), Plan 2 (field) |
| [`docs/evidence/2026-12-23/BUILD-NOTES.md`](docs/evidence/2026-12-23/BUILD-NOTES.md) | Verification notes from the build session |
| [`docs/RESEARCH-UI-REDESIGN.md`](docs/RESEARCH-UI-REDESIGN.md) | UI/UX redesign research: baseline audit, LVGL/assets, ARTEX API gaps, risks |
| [`docs/superpowers/specs/2026-12-23-artex-pocket-ui-redesign-design.md`](docs/superpowers/specs/2026-12-23-artex-pocket-ui-redesign-design.md) | "OBSIDIAN // COMMAND" design spec (tokens, icons, widgets, screens, chat) |
| [`docs/superpowers/plans/2026-12-23-artex-pocket-ui-redesign.md`](docs/superpowers/plans/2026-12-23-artex-pocket-ui-redesign.md) | 15-task implementation plan for the UI redo + level-up features |
| [`docs/design/ui-redesign/board.png`](docs/design/ui-redesign/board.png) | Concept board: dashboard, task workspace, chat, approval detail |
| [`PUBLISH.md`](PUBLISH.md) | Package record (not published) |
