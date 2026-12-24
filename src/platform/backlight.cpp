// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/backlight.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace platform {

bool set_backlight_percent(int percent) {
    const int clamped = std::clamp(percent, 1, 100);
    std::error_code ec;
    const std::filesystem::path root("/sys/class/backlight");
    if (!std::filesystem::exists(root, ec) || ec) {
        return false;
    }
    for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const std::filesystem::path dir = it->path();
        long long max = 0;
        {
            std::ifstream in(dir / "max_brightness");
            if (!(in >> max) || max <= 0) {
                continue;
            }
        }
        const long long value = std::max(1LL, (max * clamped) / 100);
        {
            std::ofstream out(dir / "brightness", std::ios::trunc);
            if (!out) {
                continue;
            }
            out << value;
            if (out) {
                return true;
            }
        }
    }
    return false;
}

} // namespace platform
