# ARTEX Pocket final device notes — 2026-12-23

No secrets. Operator token and admin password were not printed.

## Package

- `cpz-cmake --build --preset cp0-cross-rel -j6`
- `cpack --preset cp0-cross-deb`
- `dist/artex-pocket_0.1.0_rev1_arm64.deb`
- sha256 `1be7be2ae26cdc1618fca2c8143633e9b5f058dee4e3d47c4b5f39db373bd84d`
- `aarch64-linux-gnu-readelf -h` Machine: AArch64
- `python3 ~/.agents/cpz/tools/prepublish_check.py --deb dist/artex-pocket_0.1.0_rev1_arm64.deb --app-dir .` passed
- Not published.

## Install

- `./scripts/verify-device.sh fogo@Fogoputer`
- `/proc/fb`: `0 panel-mipi-dbid`
- `ldd`: `ALL_LIBS_OK`
- `/usr/bin/artex-pocket` 2730448 bytes
- APPLaunch is a user unit. Restarted. Left `active`.

## Framebuffer

APPLaunch stopped, app launched as `fogo` with the existing 0600 settings file (token present, not printed), `/dev/fb0` captured at 108800 bytes, then APPLaunch restarted. No second writer left.

- Home: Dashboard, `ONLINE`, RSS 15020 kB then 15176 kB.
- Task #7 Work / Tools / Safety strips captured. Hero showed `TURBO OFF` and `GATE ON`.
- Device `C` (remapped to right) cycled the strip.

## Field

- `wlan0` scan saw live SSIDs including Dustys-NBN and TelstraE754A1. `iw dev wlan0 info` stayed `type managed`.
- Monitor on `wlan1` only. `type monitor`, 20 frames in 8 s. `wlan0` stayed managed. Stop restored `wlan1` to `type managed`. `pgrep tcpdump` empty.
- Probe: 4 probe requests in 20 s. Not zero. Adapter restored.
- BLE: `btmgmt find` saw LE devices (example rssi -38 to -86).
- nmap: `192.168.4.34` only, top 20 ports. Host up. Open: 22/ssh, 53/domain, 445/microsoft-ds. Not a wide scan.

## Exercise task

Created `pocket-exercise-20261223` as task 7 with `"turbo": false` and `"target_gate": true`. Paused (200) and deleted (200). `GET /api/tasks` did not list the name or id 7 afterward.

The field Sync / push-assets button was not driven on the device. Asset push through `build_assets_body` was not exercised live.

## Left running

- `APPLaunch.service` user unit: active
- no `artex-pocket` process
- no `tcpdump`
- `wlan0` managed, `wlan1` managed
