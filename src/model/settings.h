// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>

namespace model {

struct Settings {
    std::string server_url = "http://100.105.91.3:8787";
    std::string username = "ARTEX";
    std::string token;
    std::string language = "en";
    std::string theme = "obsidian";
    bool animations_enabled = true;
    int brightness_percent = 100;
    int screen_timeout_seconds = 60;
    std::string last_task;
    bool field_authorization_ack = false;
    std::string field_interface;
};

std::string serialize_settings(const Settings& settings);
bool parse_settings(const std::string& text, Settings& settings, std::string* error = nullptr);

} // namespace model
