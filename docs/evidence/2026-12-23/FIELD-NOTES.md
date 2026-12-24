# Field mode evidence — 2026-12-23

Host verification only; FogoPuter was offline all session (`tailscale status`: offline, last seen ~1h; `ssh fogo@Fogoputer` timed out).

Verified on host:
- Parsers against fixtures (iw scan with open/WPA2/WPA3/WPS/hidden/5GHz/malformed; iw phy disabled channels and bands; tcpdump 802.11 probe/beacon/deauth/assoc; btmgmt named/unnamed; nmap XML/grepable).
- USB monitor interface selection refuses default-route interface; start/stop command text validated; hop plan interleaves bands.
- Capture store manifest roundtrip, newest-first list, prune skips unsynced unless forced, free-space query.
- Sync payload builders: assets (ip/http service/other service/root_domain, dedupe), scope whitelist, traffic ingest validation + 32MiB cap + header masking.
- Chunk upload flow against loopback mock: 10 MiB file -> 3 PUTs (4/4/2 MiB), complete attachment, chat with attachments, monotonic progress, 500 error keeps item pending, send_chat=false skips chat.

Pending (blocked on device):
- Real `iw scan`, monitor mode on USB Realtek `wlan1` + tcpdump pcap, probe sniffer, channel hop, restore to managed.
- BLE scan (`btmgmt`), nmap lab scan.
- Live upload/ingest/chat against sleeper ARTEX from CPZ; device RSS/disk checks.

## Live device addendum (2026-12-23)
FogoPuter came online; see `FogoPuter-RESULTS.md` and `device-screens/`. Wi-Fi scan, USB monitor/packet capture + restore, BLE discovery, nmap and multipart upload+chat verified live. Probe-sniffer live capture and traffic-ingest from CPZ remain not live-exercised; parsers/builders are host-tested.
