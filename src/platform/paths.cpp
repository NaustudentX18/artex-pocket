// SPDX-License-Identifier: AGPL-3.0-only
#include "paths.h"

#include <cstdlib>

#include <pwd.h>
#include <unistd.h>
#include <filesystem>
#include <string>

namespace platform {
namespace {

std::string env_or_empty(const char* name) {
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
}

std::string home_dir() {
    const std::string home = env_or_empty("HOME");
    if (!home.empty()) {
        return home;
    }
    // Never fall back to /tmp: config holds the bearer token and /tmp is
    // world-writable/predictable. Resolve the passwd entry instead.
    struct passwd* pw = ::getpwuid(::getuid());
    if (pw != nullptr && pw->pw_dir != nullptr && pw->pw_dir[0] != '\0') {
        return std::string(pw->pw_dir);
    }
    return {};
}

} // namespace

std::string config_file_path() {
    const std::string explicit_path = env_or_empty("ARTEX_POCKET_CONFIG");
    if (!explicit_path.empty()) {
        return explicit_path;
    }
    const std::string xdg = env_or_empty("XDG_CONFIG_HOME");
    if (!xdg.empty()) {
        return xdg + "/artex-pocket/settings.conf";
    }
    return home_dir() + "/.config/artex-pocket/settings.conf";
}

std::string data_root() {
    const std::string explicit_path = env_or_empty("ARTEX_POCKET_DATA");
    if (!explicit_path.empty()) {
        return explicit_path;
    }
    const std::string xdg = env_or_empty("XDG_DATA_HOME");
    if (!xdg.empty()) {
        return xdg + "/artex-pocket";
    }
    return home_dir() + "/.local/share/artex-pocket";
}

std::string exports_dir() {
    return data_root() + "/exports";
}

std::string captures_dir() {
    return data_root() + "/captures";
}

bool ensure_directory(const std::string& path, std::string* error) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    if (ec) {
        if (error) {
            *error = ec.message();
        }
        return false;
    }
    return true;
}

} // namespace platform
