// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>
#include <vector>

namespace model {

// One access point reported by `iw dev <if> scan`.
struct WifiObservation {
    std::string bssid;
    std::string ssid;     // empty for a hidden network
    std::string security; // "open", "WEP", "WPA", "WPA2", "WPA3" or "WPS"
    int channel{0};
    int freq_mhz{0};
    int rssi_dbm{0};
};

// One probe request seen on a monitor-mode interface.
struct ProbeObservation {
    std::string ssid;
    std::string src;
    std::string bssid;
    int rssi_dbm{0};
};

// Frame counters for one capture session.
struct PacketSummary {
    long long total{0};
    long long mgmt{0};
    long long data{0};
    long long ctrl{0};
    long long probe_req{0};
    long long beacon{0};
    long long deauth{0};
    long long assoc{0};
};

// One Bluetooth device reported by `btmgmt find`.
struct BleObservation {
    std::string mac;
    std::string name;
    std::string flags; // raw btmgmt flags token, e.g. "0x0004"
    int rssi{0};
};

struct OpenPort {
    int port{0};
    std::string proto;   // "tcp" / "udp"
    std::string service; // nmap service name, e.g. "http"
};

struct NmapHost {
    std::string addr;
    std::vector<std::string> hostnames;
    std::vector<OpenPort> open_ports;
};

// One capture file tracked in the capture manifest.
struct CaptureFile {
    std::string id;
    std::string category;
    std::string kind;
    std::string path;
    long long bytes{0};
    long long created_unix{0};
    std::string task_id;
    bool synced{false};
};

// RFC 4180 field escaping: quotes the field when it contains a comma, a double
// quote, CR or LF, and doubles every embedded quote.
std::string csv_escape(const std::string& value);

// "<category>-<kind>-<unix>-<pid>" with every character outside
// [A-Za-z0-9._-] replaced by '_' so the id is safe inside a path.
std::string make_capture_id(const std::string& category, const std::string& kind, long long now_unix,
                            int pid);

} // namespace model
