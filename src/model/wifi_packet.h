// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "model/field_capture.h"

#include <string>
#include <vector>

namespace model {

// One line of `tcpdump -i <mon> -nn -l -e` on a monitor interface.
struct ParsedPacket {
    bool ok{false};         // false for banners, summaries and unrelated lines
    std::string type;       // "mgmt", "data" or "ctrl"
    std::string subtype;    // canonical frame description, e.g. "Beacon"
    std::string src;
    std::string dst;
    std::string bssid;
    int channel{0};
    int rssi_dbm{0};
    std::string ssid;       // probe request/response and beacon only
    bool probe_request{false};
    bool beacon{false};
    bool deauth{false};
    bool assoc{false};      // association or reassociation request/response
};

// Frame classification adapted from ThreatMatrix (MIT).
ParsedPacket parse_tcpdump_80211_line(const std::string& line);

// Adds one parsed frame to the counters; a frame that did not parse is ignored.
void add_to_summary(PacketSummary& summary, const ParsedPacket& packet);

// Probe requests in `text`, one row per (source, SSID) pair in first-seen order.
std::vector<ProbeObservation> probe_rows_from_text(const std::string& text);

} // namespace model
