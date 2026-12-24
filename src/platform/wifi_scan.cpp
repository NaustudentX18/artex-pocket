// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/wifi_scan.h"

#include "platform/wifi_monitor.h"

#include "platform/capture_store.h"
#include "platform/process_runner.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>

namespace platform {
namespace {

std::string_view strip(const std::string& line) {
    const std::string_view view(line);
    const std::size_t first = view.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const std::size_t last = view.find_last_not_of(" \t\r\n");
    return view.substr(first, last - first + 1);
}

bool contains_ci(std::string_view haystack, const char* needle) {
    const std::size_t length = std::char_traits<char>::length(needle);
    if (haystack.size() < length) {
        return false;
    }
    for (std::size_t i = 0; i + length <= haystack.size(); ++i) {
        std::size_t j = 0;
        while (j < length &&
               std::tolower(static_cast<unsigned char>(haystack[i + j])) ==
                   std::tolower(static_cast<unsigned char>(needle[j]))) {
            ++j;
        }
        if (j == length) {
            return true;
        }
    }
    return false;
}

bool starts_with(std::string_view text, const char* prefix) {
    const std::size_t length = std::char_traits<char>::length(prefix);
    return text.size() >= length && text.compare(0, length, prefix) == 0;
}

// Leading number of a field such as "2462", "2462.0" or "-45.00 dBm".
bool parse_number(std::string_view text, int* out) {
    const std::string copy(text);
    char* end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    if (end == copy.c_str()) {
        return false;
    }
    *out = static_cast<int>(std::lround(value));
    return true;
}

bool is_mac_like(std::string_view text) {
    if (text.size() != 17) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (i % 3 == 2) {
            if (text[i] != ':') {
                return false;
            }
        }
        else if (std::isxdigit(static_cast<unsigned char>(text[i])) == 0) {
            return false;
        }
    }
    return true;
}

int channel_for_freq(int freq_mhz) {
    if (freq_mhz >= 2412 && freq_mhz <= 2472) {
        return (freq_mhz - 2407) / 5;
    }
    if (freq_mhz == 2484) {
        return 14;
    }
    if (freq_mhz >= 5000 && freq_mhz <= 5900) {
        return (freq_mhz - 5000) / 5;
    }
    if (freq_mhz >= 5955) {
        return (freq_mhz - 5950) / 5;
    }
    return 0;
}

std::string one_line(std::string text, std::size_t limit = 400) {
    for (char& c : text) {
        if (c == '\n' || c == '\r' || c == '\t') {
            c = ' ';
        }
    }
    while (!text.empty() && text.front() == ' ') {
        text.erase(text.begin());
    }
    while (!text.empty() && text.back() == ' ') {
        text.pop_back();
    }
    if (text.size() > limit) {
        text.resize(limit);
    }
    return text;
}

} // namespace

std::vector<model::WifiObservation> parse_iw_scan(const std::string& text) {
    std::vector<model::WifiObservation> result;

    model::WifiObservation current;
    bool has_bss = false;
    bool seen_freq = false;
    bool seen_signal = false;
    bool seen_rsn = false;
    bool seen_wpa = false;
    bool seen_sae = false;
    bool seen_wps = false;
    bool privacy_in_caps = false;

    const auto flush = [&]() {
        if (has_bss && seen_freq && seen_signal) {
            if (seen_sae) {
                current.security = "WPA3";
            }
            else if (seen_rsn) {
                current.security = "WPA2";
            }
            else if (seen_wpa) {
                current.security = "WPA";
            }
            else if (privacy_in_caps) {
                current.security = "WEP";
            }
            else if (seen_wps) {
                current.security = "WPS";
            }
            else {
                current.security = "open";
            }
            result.push_back(current);
        }
        current = model::WifiObservation{};
        has_bss = false;
        seen_freq = false;
        seen_signal = false;
        seen_rsn = false;
        seen_wpa = false;
        seen_sae = false;
        seen_wps = false;
        privacy_in_caps = false;
    };

    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t newline = text.find('\n', pos);
        const bool is_last = newline == std::string::npos;
        const std::string line = is_last ? text.substr(pos) : text.substr(pos, newline - pos);
        const std::string_view trimmed = strip(line);

        if (starts_with(trimmed, "BSS ")) {
            std::string_view mac = trimmed.substr(4);
            const std::size_t paren = mac.find('(');
            // "BSS Load:" and friends carry no parenthesis: they are
            // information elements of the open block, not a new block.
            if (paren != std::string_view::npos) {
                mac = mac.substr(0, paren);
                while (!mac.empty() && std::isspace(static_cast<unsigned char>(mac.back())) != 0) {
                    mac.remove_suffix(1);
                }
                flush();
                if (is_mac_like(mac)) {
                    current.bssid = std::string(mac);
                    has_bss = true;
                }
                // else: a malformed block header; its elements are ignored.
            }
        }
        else if (has_bss) {
            if (starts_with(trimmed, "freq:")) {
                int freq = 0;
                if (parse_number(trimmed.substr(5), &freq)) {
                    current.freq_mhz = freq;
                    current.channel = channel_for_freq(freq);
                    seen_freq = true;
                }
            }
            else if (starts_with(trimmed, "signal:")) {
                int dbm = 0;
                if (parse_number(trimmed.substr(7), &dbm)) {
                    current.rssi_dbm = dbm;
                    seen_signal = true;
                }
            }
            else if (starts_with(trimmed, "capability:")) {
                if (contains_ci(trimmed, "privacy")) {
                    privacy_in_caps = true;
                }
            }
            else if (starts_with(trimmed, "SSID:")) {
                // iw prints "SSID: <name>"; one separator space is dropped and
                // any further leading spaces belong to the SSID itself.
                std::string ssid(trimmed.substr(5));
                if (!ssid.empty() && ssid.front() == ' ') {
                    ssid.erase(0, 1);
                }
                current.ssid = ssid;
            }
            else if (starts_with(trimmed, "RSN:")) {
                seen_rsn = true;
            }
            else if (starts_with(trimmed, "WPA:")) {
                seen_wpa = true;
            }
            else if (contains_ci(trimmed, "authentication suites:") || contains_ci(trimmed, "akm:")) {
                // iw indents these inside the RSN/WPA block ("* AKM: SAE").
                if (contains_ci(trimmed, "sae")) {
                    seen_sae = true;
                }
            }
            else if (starts_with(trimmed, "WPS:")) {
                seen_wps = true;
            }
        }

        if (is_last) {
            break;
        }
        pos = newline + 1;
    }
    flush();

    std::sort(result.begin(), result.end(),
              [](const model::WifiObservation& a, const model::WifiObservation& b) {
                  if (a.rssi_dbm != b.rssi_dbm) {
                      return a.rssi_dbm > b.rssi_dbm;
                  }
                  return a.bssid < b.bssid;
              });
    return result;
}

std::vector<model::WifiObservation> scan_wifi(const std::string& iface, bool as_root,
                                              std::string* error) {
    if (!valid_interface_name(iface)) {
        if (error != nullptr) {
            *error = "invalid interface name";
        }
        return {};
    }
    const ProcessResult result = run_process({"iw", "dev", iface, "scan"}, 30000, as_root);
    if (!result.started || result.timed_out) {
        if (error != nullptr) {
            *error = result.error.empty() ? "iw scan did not run" : result.error;
        }
        return {};
    }
    if (result.exit_code != 0) {
        if (error != nullptr) {
            const std::string detail = one_line(result.output);
            *error = "iw dev " + iface + " scan failed" + (detail.empty() ? "" : ": " + detail);
        }
        return {};
    }
    return parse_iw_scan(result.output);
}

bool export_wifi_csv(const std::string& path, const std::vector<model::WifiObservation>& rows,
                     std::string* error) {
    std::vector<std::vector<std::string>> out;
    out.reserve(rows.size());
    for (const auto& row : rows) {
        out.push_back({row.bssid, row.ssid, row.security, std::to_string(row.channel),
                       std::to_string(row.freq_mhz), std::to_string(row.rssi_dbm)});
    }
    return write_csv_file(path, {"bssid", "ssid", "security", "channel", "freq_mhz", "rssi_dbm"}, out,
                          error);
}

std::vector<std::string> wireless_interfaces() {
    std::vector<std::string> interfaces;
    std::error_code ec;
    const std::filesystem::path net("/sys/class/net");
    for (std::filesystem::directory_iterator it(net, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code sub;
        if (std::filesystem::exists(it->path() / "wireless", sub) && !sub) {
            interfaces.push_back(it->path().filename().string());
        }
    }
    std::sort(interfaces.begin(), interfaces.end());
    return interfaces;
}

std::vector<std::string> usb_wireless_interfaces() {
    std::vector<std::string> interfaces;
    std::error_code ec;
    const std::filesystem::path net("/sys/class/net");
    for (std::filesystem::directory_iterator it(net, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code sub;
        if (!std::filesystem::exists(it->path() / "wireless", sub) || sub) {
            continue;
        }
        const std::filesystem::path device = std::filesystem::canonical(it->path() / "device", sub);
        if (sub) {
            continue;
        }
        if (device.string().find("/usb") != std::string::npos) {
            interfaces.push_back(it->path().filename().string());
        }
    }
    std::sort(interfaces.begin(), interfaces.end());
    return interfaces;
}

std::string default_route_interface() {
    std::ifstream in("/proc/net/route");
    std::string line;
    std::string best;
    long best_metric = -1;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        std::string iface;
        std::string destination;
        std::string gateway;
        std::string flags;
        std::string refcnt;
        std::string use;
        std::string metric;
        std::string mask;
        std::string mtu;
        std::string window;
        std::string irtt;
        if (!(fields >> iface >> destination >> gateway >> flags >> refcnt >> use >> metric >> mask >>
              mtu >> window >> irtt)) {
            continue;
        }
        if (destination != "00000000") {
            continue;
        }
        const long flag_bits = std::strtol(flags.c_str(), nullptr, 16);
        if ((flag_bits & 0x1L) == 0) { // RTF_UP
            continue;
        }
        const long metric_value = std::strtol(metric.c_str(), nullptr, 10);
        if (best_metric < 0 || metric_value < best_metric) {
            best = iface;
            best_metric = metric_value;
        }
    }
    return best;
}

} // namespace platform
