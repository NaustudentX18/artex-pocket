// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/wifi_monitor.h"

#include "platform/process_runner.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>
#include <sstream>

namespace platform {
namespace {

std::string trim(const std::string& value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

bool contains_ci(const std::string& haystack, const char* needle) {
    const std::size_t length = std::char_traits<char>::length(needle);
    if (haystack.size() < length) {
        return false;
    }
    for (std::size_t i = 0; i + length <= haystack.size(); ++i) {
        std::size_t j = 0;
        while (j < length && std::tolower(static_cast<unsigned char>(haystack[i + j])) ==
                                 std::tolower(static_cast<unsigned char>(needle[j]))) {
            ++j;
        }
        if (j == length) {
            return true;
        }
    }
    return false;
}

char band_for_frequency(int freq_mhz) {
    if (freq_mhz >= 2400 && freq_mhz < 2500) {
        return '2';
    }
    if (freq_mhz >= 4900 && freq_mhz < 5925) {
        return '5';
    }
    if (freq_mhz >= 5925 && freq_mhz < 7125) {
        return '6';
    }
    return '?';
}


std::string one_line(std::string text) {
    for (char& c : text) {
        if (c == '\n' || c == '\r' || c == '\t') {
            c = ' ';
        }
    }
    return trim(text);
}

bool run_as_root(const std::vector<std::string>& argv, std::string* error) {
    const ProcessResult result = run_process(argv, 15000, true);
    if (result.started && !result.timed_out && result.exit_code == 0) {
        return true;
    }
    if (error != nullptr) {
        std::string command;
        for (const auto& arg : argv) {
            command += (command.empty() ? "" : " ") + arg;
        }
        std::string detail = result.error.empty() ? one_line(result.output) : result.error;
        if (detail.size() > 300) {
            detail.resize(300);
        }
        *error = "sudo -n " + command + " failed" + (detail.empty() ? "" : ": " + detail);
    }
    return false;
}

} // namespace

std::vector<HopChannel> parse_iw_phy_channels(const std::string& text) {
    std::vector<HopChannel> channels;
    std::set<std::pair<int, int>> seen;
    bool in_frequencies = false;

    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        if (line.find("Frequencies:") != std::string::npos) {
            in_frequencies = true;
            continue;
        }
        if (!in_frequencies) {
            continue;
        }
        const std::string trimmed = trim(line);
        if (trimmed.empty()) {
            continue;
        }
        if (trimmed.front() != '*') {
            in_frequencies = false; // next section
            continue;
        }

        const std::size_t star = line.find('*');
        const std::size_t mhz = line.find(" MHz");
        const std::size_t open = line.find('[', star);
        const std::size_t close = line.find(']', open);
        if (star == std::string::npos || mhz == std::string::npos || mhz <= star ||
            open == std::string::npos || close == std::string::npos || close <= open + 1 ||
            open < mhz) {
            continue;
        }
        const std::string freq_text = trim(line.substr(star + 1, mhz - star - 1));
        char* end = nullptr;
        const double freq_value = std::strtod(freq_text.c_str(), &end);
        if (end == freq_text.c_str()) {
            continue;
        }
        const std::string channel_text = line.substr(open + 1, close - open - 1);
        end = nullptr;
        const long channel_value = std::strtol(channel_text.c_str(), &end, 10);
        if (end == channel_text.c_str() || channel_value <= 0) {
            continue;
        }

        HopChannel hop;
        hop.freq_mhz = static_cast<int>(freq_value);
        hop.channel = static_cast<int>(channel_value);
        hop.band = band_for_frequency(hop.freq_mhz);
        hop.disabled = contains_ci(line, "(disabled)");
        if (!seen.insert({hop.freq_mhz, hop.channel}).second) {
            continue;
        }
        channels.push_back(hop);
    }
    return channels;
}

std::vector<int> make_hop_plan(const std::vector<HopChannel>& channels) {
    std::vector<int> band_2;
    std::vector<int> band_5;
    std::vector<int> band_6;
    for (const auto& hop : channels) {
        if (hop.disabled || hop.channel <= 0) {
            continue;
        }
        if (hop.band == '2') {
            band_2.push_back(hop.channel);
        }
        else if (hop.band == '5') {
            band_5.push_back(hop.channel);
        }
        else if (hop.band == '6') {
            band_6.push_back(hop.channel);
        }
    }

    const std::size_t longest = std::max({band_2.size(), band_5.size(), band_6.size()});
    std::vector<int> plan;
    std::set<int> seen;
    for (std::size_t index = 0; index < longest; ++index) {
        const std::vector<const std::vector<int>*> bands{&band_2, &band_5, &band_6};
        for (const std::vector<int>* band : bands) {
            if (index >= band->size()) {
                continue;
            }
            const int channel = (*band)[index];
            if (seen.insert(channel).second) {
                plan.push_back(channel);
            }
        }
    }
    return plan;
}

bool valid_interface_name(const std::string& iface) {
    if (iface.empty() || iface.size() > 15 || iface.front() == '-') {
        return false;
    }
    for (char c : iface) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) == 0 && c != '.' && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

std::string select_monitor_interface(const std::vector<std::string>& usb_wireless,
                                     const std::string& default_iface, std::string* error) {
    if (default_iface.empty()) {
        if (error != nullptr) {
            *error = "Cannot tell which interface is the uplink; refusing monitor mode";
        }
        return {};
    }
    std::vector<std::string> candidates;
    for (const auto& iface : usb_wireless) {
        if (valid_interface_name(iface) && iface != default_iface) {
            candidates.push_back(iface);
        }
    }
    std::sort(candidates.begin(), candidates.end());
    if (candidates.empty()) {
        if (error != nullptr) {
            *error = usb_wireless.empty()
                         ? std::string("No USB monitor adapter; onboard Wi-Fi stays managed")
                         : "No USB monitor adapter; " + default_iface +
                               " is the uplink and must stay managed";
        }
        return {};
    }
    return candidates.front();
}

bool monitor_start(const std::string& iface, std::string* error) {
    if (!valid_interface_name(iface)) {
        if (error != nullptr) {
            *error = "invalid interface name";
        }
        return false;
    }
    if (!run_as_root({"iw", "dev", iface, "set", "type", "monitor"}, error)) {
        return false;
    }
    return run_as_root({"ip", "link", "set", iface, "up"}, error);
}

bool monitor_stop(const std::string& iface, std::string* error) {
    if (!valid_interface_name(iface)) {
        if (error != nullptr) {
            *error = "invalid interface name";
        }
        return false;
    }
    if (!run_as_root({"ip", "link", "set", iface, "down"}, error)) {
        return false;
    }
    if (!run_as_root({"iw", "dev", iface, "set", "type", "managed"}, error)) {
        return false;
    }
    return run_as_root({"ip", "link", "set", iface, "up"}, error);
}

std::string channel_hop_script(const std::string& iface, const std::vector<int>& channels) {
    if (!valid_interface_name(iface)) {
        return {};
    }
    std::vector<int> usable;
    for (int channel : channels) {
        if (channel > 0) {
            usable.push_back(channel);
        }
    }
    if (usable.empty()) {
        return {};
    }

    std::string script = "#!/bin/sh\n# ARTEX Pocket channel hopper\nIFACE='" + iface + "'\nwhile true; do\n";
    for (int channel : usable) {
        script += "  iw dev \"$IFACE\" set channel " + std::to_string(channel) +
                  " >/dev/null 2>&1 || true\n  sleep 0.35\n";
    }
    script += "done\n";
    return script;
}

} // namespace platform
