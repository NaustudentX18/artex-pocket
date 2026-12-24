// SPDX-License-Identifier: AGPL-3.0-only
#include "settings.h"

#include <sstream>
#include <vector>

namespace model {
namespace {

std::string one_line(std::string value) {
    for (char& c : value) {
        if (c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    return value;
}

} // namespace

std::string serialize_settings(const Settings& s) {
    std::ostringstream out;
    out << "server_url=" << one_line(s.server_url) << '\n';
    out << "username=" << one_line(s.username) << '\n';
    out << "token=" << one_line(s.token) << '\n';
    out << "language=" << one_line(s.language) << '\n';
    out << "theme=" << one_line(s.theme) << '\n';
    out << "animations=" << (s.animations_enabled ? "1" : "0") << '\n';
    out << "brightness_percent=" << s.brightness_percent << '\n';
    out << "screen_timeout_seconds=" << s.screen_timeout_seconds << '\n';
    out << "last_task=" << one_line(s.last_task) << '\n';
    out << "field_authorization_ack=" << (s.field_authorization_ack ? "1" : "0") << '\n';
    out << "field_interface=" << one_line(s.field_interface) << '\n';
    return out.str();
}

bool parse_settings(const std::string& text, Settings& s, std::string* error) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        if (key == "server_url") {
            s.server_url = value;
        } else if (key == "username") {
            s.username = value;
        } else if (key == "token") {
            s.token = value;
        } else if (key == "language") {
            s.language = value;
        } else if (key == "theme") {
            s.theme = value;
        } else if (key == "animations") {
            s.animations_enabled = (value == "1" || value == "true");
        } else if (key == "brightness_percent") {
            try { s.brightness_percent = std::stoi(value); } catch (...) { /* keep default */ }
        } else if (key == "screen_timeout_seconds") {
            try { s.screen_timeout_seconds = std::stoi(value); } catch (...) { /* keep default */ }
        } else if (key == "last_task") {
            s.last_task = value;
        } else if (key == "field_authorization_ack") {
            s.field_authorization_ack = (value == "1" || value == "true");
        } else if (key == "field_interface") {
            s.field_interface = value;
        }
    }
    (void)error;
    return true;
}

} // namespace model
