// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>

namespace platform {

// Per-user writable config file: $ARTEX_POCKET_CONFIG, else
// $XDG_CONFIG_HOME/artex-pocket/settings.conf, else ~/.config/artex-pocket/settings.conf.
std::string config_file_path();

// Per-user data root: $ARTEX_POCKET_DATA, else $XDG_DATA_HOME/artex-pocket,
// else ~/.local/share/artex-pocket.
std::string data_root();

std::string exports_dir();
std::string captures_dir();

bool ensure_directory(const std::string& path, std::string* error = nullptr);

} // namespace platform
