// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "model/settings.h"

#include <functional>
#include <string>

namespace app {

// Persisted settings file (key=value). Writes atomically; chmod 0600 when a
// token is present. Never stores the password.
class SettingsStore {
public:
    explicit SettingsStore(std::string path);

    bool load(std::string* error = nullptr);
    bool save(std::string* error = nullptr) const;

    const model::Settings& settings() const { return settings_; }
    model::Settings& mutable_settings() { return settings_; }
    bool update(const std::function<void(model::Settings&)>& mutate, std::string* error = nullptr);
    const std::string& path() const { return path_; }

private:
    std::string path_;
    model::Settings settings_;
};

} // namespace app
