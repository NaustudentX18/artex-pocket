// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/ble_scan.h"

#include "platform/capture_store.h"
#include "platform/process_runner.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <string_view>

namespace platform {
namespace {

std::vector<std::string> split_tokens(const std::string& line) {
    std::vector<std::string> tokens;
    std::size_t pos = 0;
    while (pos < line.size()) {
        const std::size_t start = line.find_first_not_of(" \t\r", pos);
        if (start == std::string::npos) {
            break;
        }
        const std::size_t end = line.find_first_of(" \t\r", start + 1);
        const std::size_t stop = end == std::string::npos ? line.size() : end;
        tokens.push_back(line.substr(start, stop - start));
        pos = stop;
    }
    return tokens;
}

bool is_mac(const std::string& text) {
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

std::string lower_mac(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

bool is_hci_token(const std::string& token) {
    if (token.size() < 4 || token.compare(0, 3, "hci") != 0) {
        return false;
    }
    return std::all_of(token.begin() + 3, token.end(),
                       [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; });
}

std::string join_from(const std::vector<std::string>& tokens, std::size_t index) {
    std::string text;
    for (std::size_t i = index; i < tokens.size(); ++i) {
        if (!text.empty()) {
            text += ' ';
        }
        text += tokens[i];
    }
    return text;
}

std::string one_line(std::string text) {
    for (char& c : text) {
        if (c == '\n' || c == '\r' || c == '\t') {
            c = ' ';
        }
    }
    const std::size_t first = text.find_first_not_of(' ');
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(' ');
    return text.substr(first, last - first + 1);
}

} // namespace

std::vector<model::BleObservation> parse_btmgmt_find(const std::string& text) {
    std::map<std::string, model::BleObservation> merged;
    std::string last_mac;

    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t newline = text.find('\n', pos);
        const bool is_last = newline == std::string::npos;
        const std::string line = is_last ? text.substr(pos) : text.substr(pos, newline - pos);

        const std::size_t dev_found = line.find("dev_found:");
        if (dev_found != std::string::npos) {
            const std::vector<std::string> tokens = split_tokens(line.substr(dev_found + 10));
            if (tokens.empty() || !is_mac(tokens[0])) {
                if (is_last) {
                    break;
                }
                pos = newline + 1;
                continue;
            }
            const std::string mac = lower_mac(tokens[0]);
            model::BleObservation& device = merged[mac];
            device.mac = mac;
            last_mac = mac;
            for (std::size_t i = 1; i < tokens.size(); ++i) {
                if (tokens[i] == "rssi" && i + 1 < tokens.size()) {
                    char* end = nullptr;
                    const long value = std::strtol(tokens[i + 1].c_str(), &end, 10);
                    if (end != tokens[i + 1].c_str() && value != 0) {
                        device.rssi = static_cast<int>(value);
                    }
                    ++i;
                }
                else if (tokens[i] == "flags" && i + 1 < tokens.size()) {
                    device.flags = tokens[i + 1];
                    ++i;
                }
                else if (tokens[i] == "name") {
                    const std::string name = join_from(tokens, i + 1);
                    if (!name.empty() && device.name.empty()) {
                        device.name = name;
                    }
                    break;
                }
            }
        }
        else {
            // Standalone name line: "hci0 name: <mac>? <text>".
            const std::vector<std::string> tokens = split_tokens(line);
            std::size_t index = 0;
            if (!tokens.empty() && is_hci_token(tokens[0])) {
                index = 1;
            }
            if (index < tokens.size() && (tokens[index] == "name" || tokens[index] == "name:")) {
                ++index;
                std::string mac = last_mac;
                if (index < tokens.size() && is_mac(tokens[index])) {
                    mac = lower_mac(tokens[index]);
                    ++index;
                }
                const std::string name = join_from(tokens, index);
                if (!mac.empty() && !name.empty()) {
                    model::BleObservation& device = merged[mac];
                    device.mac = mac;
                    if (device.name.empty()) {
                        device.name = name;
                    }
                }
            }
        }

        if (is_last) {
            break;
        }
        pos = newline + 1;
    }

    std::vector<model::BleObservation> result;
    result.reserve(merged.size());
    for (const auto& entry : merged) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<model::BleObservation> scan_ble(int timeout_ms, std::string* error) {
    const ProcessResult result = run_process({"btmgmt", "find"}, timeout_ms, true);
    if (!result.started) {
        if (error != nullptr) {
            *error = result.error.empty() ? "btmgmt find did not run" : result.error;
        }
        return {};
    }
    if (result.timed_out) {
        // Expected: btmgmt discovers until it is stopped.
        return parse_btmgmt_find(result.output);
    }
    if (result.exit_code != 0) {
        if (error != nullptr) {
            const std::string detail = one_line(result.output);
            *error = "btmgmt find failed" + (detail.empty() ? "" : ": " + detail);
        }
        return {};
    }
    return parse_btmgmt_find(result.output);
}

bool export_ble_csv(const std::string& path, const std::vector<model::BleObservation>& rows,
                    std::string* error) {
    std::vector<std::vector<std::string>> out;
    out.reserve(rows.size());
    for (const auto& row : rows) {
        out.push_back({row.mac, row.name, row.flags, std::to_string(row.rssi)});
    }
    return write_csv_file(path, {"mac", "name", "flags", "rssi"}, out, error);
}

} // namespace platform
