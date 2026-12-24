// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>

namespace app {

// Minimal EN/JA/ZH string table. Unknown keys fall back to the English key.
std::string tr(const std::string& language, const std::string& key);
bool is_cjk_language(const std::string& language);
std::string next_language(const std::string& language);

} // namespace app
