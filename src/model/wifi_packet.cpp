// SPDX-License-Identifier: AGPL-3.0-only
// Frame classification adapted from ThreatMatrix (MIT).
#include "model/wifi_packet.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <set>

namespace model {
namespace {

std::string lower(std::string value) {
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

std::string trim(const std::string& value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

int freq_to_channel(int freq) {
    if (freq >= 2412 && freq <= 2472) {
        return (freq - 2407) / 5;
    }
    if (freq == 2484) {
        return 14;
    }
    if (freq >= 5000 && freq <= 5900) {
        return (freq - 5000) / 5;
    }
    if (freq >= 5955 && freq <= 7115) {
        return (freq - 5950) / 5;
    }
    return 0;
}

bool looks_like_mac(const std::string& line, std::size_t offset) {
    if (offset + 17 > line.size()) {
        return false;
    }
    for (std::size_t i = 0; i < 17; ++i) {
        const char c = line[offset + i];
        if (i % 3 == 2) {
            if (c != ':') {
                return false;
            }
        }
        else if (std::isxdigit(static_cast<unsigned char>(c)) == 0) {
            return false;
        }
    }
    return true;
}

std::string mac_after(const std::string& line, const char* tag) {
    const std::size_t pos = line.find(tag);
    if (pos == std::string::npos || !looks_like_mac(line, pos + std::strlen(tag))) {
        return {};
    }
    return line.substr(pos + std::strlen(tag), 17);
}

enum class FrameKind {
    Management,
    Control,
    Data,
};

struct FramePattern {
    const char* text;
    FrameKind kind;
    const char* canonical;
};

// Longest phrases first so "QoS Data" never matches "Data" and "Block Ack
// Request" never matches "Block Ack". Matching happens on the token after the
// address fields, never on the whole line, so an SSID such as "Public Auth
// Data" cannot reclassify a Beacon.
const FramePattern kFramePatterns[] = {
    {"Reassociation Response", FrameKind::Management, "Reassociation Response"},
    {"Reassociation Request", FrameKind::Management, "Reassociation Request"},
    {"Timing Advertisement", FrameKind::Management, "Timing Advertisement"},
    {"Association Response", FrameKind::Management, "Association Response"},
    {"Association Request", FrameKind::Management, "Association Request"},
    {"DeAuthentication", FrameKind::Management, "DeAuth"},
    {"Deauthentication", FrameKind::Management, "DeAuth"},
    {"Disassociation", FrameKind::Management, "Disassoc"},
    {"Disassoc", FrameKind::Management, "Disassoc"},
    {"Probe Request", FrameKind::Management, "Probe Request"},
    {"Probe Response", FrameKind::Management, "Probe Response"},
    {"Authentication", FrameKind::Management, "Authentication"},
    {"Action", FrameKind::Management, "Action"},
    {"Beacon", FrameKind::Management, "Beacon"},
    {"ATIM", FrameKind::Management, "ATIM"},
    {"Measurement", FrameKind::Management, "Measurement"},
    {"Block Ack Request", FrameKind::Control, "Block Ack Request"},
    {"Block Ack", FrameKind::Control, "Block Ack"},
    {"VHT NDP Announcement", FrameKind::Control, "VHT NDP Announcement"},
    {"Control Wrapper", FrameKind::Control, "Control Wrapper"},
    {"CF-End+CF-Ack", FrameKind::Control, "CF-End+CF-Ack"},
    {"CF-End", FrameKind::Control, "CF-End"},
    {"PS-Poll", FrameKind::Control, "PS-Poll"},
    {"Trigger", FrameKind::Control, "Trigger"},
    {"BAR", FrameKind::Control, "Block Ack Request"},
    {"RTS", FrameKind::Control, "RTS"},
    {"CTS", FrameKind::Control, "CTS"},
    {"ACK", FrameKind::Control, "ACK"},
    {"BA", FrameKind::Control, "Block Ack"},
    {"QoS Data CF-Ack+CF-Poll", FrameKind::Data, "QoS Data"},
    {"QoS Data CF-Ack", FrameKind::Data, "QoS Data"},
    {"QoS Data CF-Poll", FrameKind::Data, "QoS Data"},
    {"QoS Data", FrameKind::Data, "QoS Data"},
    {"QoS Null", FrameKind::Data, "QoS Null"},
    {"QoS CF-Ack+CF-Poll", FrameKind::Data, "QoS Data"},
    {"QoS CF-Ack", FrameKind::Data, "QoS Data"},
    {"QoS CF-Poll", FrameKind::Data, "QoS Data"},
    {"Null function", FrameKind::Data, "Null"},
    {"Data CF-Ack+CF-Poll", FrameKind::Data, "Data"},
    {"Data CF-Ack", FrameKind::Data, "Data"},
    {"Data CF-Poll", FrameKind::Data, "Data"},
    {"Data", FrameKind::Data, "Data"},
    {"Null", FrameKind::Data, "Null"},
};

const char* type_name(FrameKind kind) {
    switch (kind) {
    case FrameKind::Management:
        return "mgmt";
    case FrameKind::Control:
        return "ctrl";
    case FrameKind::Data:
        return "data";
    }
    return "ctrl";
}

bool matches_at(const std::string& lowered, const std::string& token) {
    if (lowered.size() < token.size() || lowered.compare(0, token.size(), lower(token)) != 0) {
        return false;
    }
    if (lowered.size() == token.size()) {
        return true;
    }
    const char next = lowered[token.size()];
    return next == ' ' || next == '(' || next == ',' || next == ':' || next == ']';
}

// Offset of the first character after the last frame address field.
std::size_t frame_description_offset(const std::string& line) {
    static const char* const kTags[] = {"BSSID:", "SA:", "DA:", "RA:", "TA:"};
    std::size_t end = 0;
    for (const char* tag : kTags) {
        std::size_t search = 0;
        while (true) {
            const std::size_t pos = line.find(tag, search);
            if (pos == std::string::npos) {
                break;
            }
            const bool preceded_by_space = pos > 0 && line[pos - 1] == ' ';
            const std::size_t address_start = pos + std::strlen(tag);
            if (preceded_by_space && looks_like_mac(line, address_start)) {
                end = std::max(end, address_start + 17);
            }
            search = pos + 1;
        }
    }
    return end;
}

std::string extract_parenthesized(const std::string& text) {
    const std::size_t open = text.find('(');
    if (open == std::string::npos) {
        return {};
    }
    const std::size_t close = text.find(')', open + 1);
    if (close == std::string::npos) {
        return {};
    }
    return text.substr(open + 1, close - open - 1);
}

} // namespace

ParsedPacket parse_tcpdump_80211_line(const std::string& line) {
    ParsedPacket packet;
    if (line.size() < 24 || std::isdigit(static_cast<unsigned char>(line[0])) == 0) {
        return packet;
    }
    const std::size_t mhz = line.find(" MHz");
    const std::size_t dbm = line.find("dBm");
    if (mhz == std::string::npos && dbm == std::string::npos) {
        return packet;
    }
    packet.ok = true;

    if (mhz != std::string::npos && mhz > 0) {
        const std::size_t start = line.rfind(' ', mhz - 1);
        if (start != std::string::npos && start + 1 < mhz) {
            packet.channel = freq_to_channel(std::atoi(line.substr(start + 1, mhz - start - 1).c_str()));
        }
    }
    if (dbm != std::string::npos) {
        std::size_t begin = dbm;
        while (begin > 0 && line[begin - 1] == ' ') {
            --begin;
        }
        std::size_t num_begin = begin;
        while (num_begin > 0 && (std::isdigit(static_cast<unsigned char>(line[num_begin - 1])) != 0 ||
                                 line[num_begin - 1] == '-')) {
            --num_begin;
        }
        if (num_begin < begin) {
            packet.rssi_dbm = std::atoi(line.substr(num_begin, begin - num_begin).c_str());
        }
    }

    packet.src = mac_after(line, " SA:");
    if (packet.src.empty()) {
        packet.src = mac_after(line, " TA:");
    }
    packet.dst = mac_after(line, " DA:");
    if (packet.dst.empty()) {
        packet.dst = mac_after(line, " RA:");
    }
    packet.bssid = mac_after(line, " BSSID:");

    const std::string remainder = trim(line.substr(frame_description_offset(line)));
    const std::string lowered_remainder = lower(remainder);

    bool matched = false;
    for (const auto& pattern : kFramePatterns) {
        if (!matches_at(lowered_remainder, pattern.text)) {
            continue;
        }
        packet.subtype = pattern.canonical;
        packet.type = type_name(pattern.kind);
        matched = true;
        break;
    }
    if (!matched) {
        // Unrecognised description: classify only the token before any '(' so
        // an SSID cannot inject keywords.
        const std::string head = lower(remainder.substr(0, remainder.find('(')));
        if (head.find("beacon") != std::string::npos || head.find("probe") != std::string::npos ||
            head.find("auth") != std::string::npos || head.find("assoc") != std::string::npos ||
            head.find("action") != std::string::npos) {
            packet.type = "mgmt";
        }
        else if (head.find("data") != std::string::npos || head.find("qos") != std::string::npos ||
                 head.find("null") != std::string::npos) {
            packet.type = "data";
        }
        else {
            packet.type = "ctrl";
        }
    }

    packet.probe_request = packet.subtype == "Probe Request";
    packet.beacon = packet.subtype == "Beacon";
    packet.deauth = packet.subtype == "DeAuth";
    packet.assoc = packet.subtype == "Association Request" ||
                   packet.subtype == "Association Response" ||
                   packet.subtype == "Reassociation Request" ||
                   packet.subtype == "Reassociation Response";

    if (packet.subtype == "Probe Request" || packet.subtype == "Probe Response" ||
        packet.subtype == "Beacon") {
        packet.ssid = extract_parenthesized(remainder);
    }
    return packet;
}

void add_to_summary(PacketSummary& summary, const ParsedPacket& packet) {
    if (!packet.ok) {
        return;
    }
    ++summary.total;
    if (packet.type == "mgmt") {
        ++summary.mgmt;
    }
    else if (packet.type == "data") {
        ++summary.data;
    }
    else if (packet.type == "ctrl") {
        ++summary.ctrl;
    }
    if (packet.probe_request) {
        ++summary.probe_req;
    }
    if (packet.beacon) {
        ++summary.beacon;
    }
    if (packet.deauth) {
        ++summary.deauth;
    }
    if (packet.assoc) {
        ++summary.assoc;
    }
}

std::vector<ProbeObservation> probe_rows_from_text(const std::string& text) {
    std::vector<ProbeObservation> rows;
    std::set<std::pair<std::string, std::string>> seen;

    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t newline = text.find('\n', pos);
        const bool is_last = newline == std::string::npos;
        const std::string line = is_last ? text.substr(pos) : text.substr(pos, newline - pos);
        const ParsedPacket packet = parse_tcpdump_80211_line(line);
        if (packet.ok && packet.probe_request && seen.insert({packet.src, packet.ssid}).second) {
            rows.push_back(ProbeObservation{packet.ssid, packet.src, packet.bssid, packet.rssi_dbm});
        }
        if (is_last) {
            break;
        }
        pos = newline + 1;
    }
    return rows;
}

} // namespace model
