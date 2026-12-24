// SPDX-License-Identifier: AGPL-3.0-only
#include "settings_store.h"

#include "platform/paths.h"

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace app {

SettingsStore::SettingsStore(std::string path) : path_(std::move(path)) {}

bool SettingsStore::load(std::string* error) {
    std::ifstream in(path_);
    if (!in) {
        if (error) {
            *error = "settings file missing; using defaults";
        }
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return model::parse_settings(text, settings_, error);
}

bool SettingsStore::save(std::string* error) const {
    std::error_code ec;
    const std::filesystem::path target(path_);
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            if (error) {
                *error = ec.message();
            }
            return false;
        }
    }
    // The file carries the bearer token: create it 0600 from the first byte
    // (never a umask-0644 window), write, fsync, then atomically replace.
    const std::string tmp = path_ + ".tmp";
    ::unlink(tmp.c_str());
    const mode_t mode = settings_.token.empty() ? 0644 : 0600;
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, mode);
    if (fd < 0) {
        if (error) {
            *error = "cannot open settings for writing: " + std::string(std::strerror(errno));
        }
        return false;
    }
    const std::string text = model::serialize_settings(settings_);
    std::size_t written = 0;
    while (written < text.size()) {
        const ssize_t n = ::write(fd, text.data() + written, text.size() - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            const std::string why = std::strerror(errno);
            ::close(fd);
            ::unlink(tmp.c_str());
            if (error) {
                *error = "failed writing settings: " + why;
            }
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    if (::fchmod(fd, mode) != 0) {
        const std::string why = std::strerror(errno);
        ::close(fd);
        ::unlink(tmp.c_str());
        if (error) {
            *error = "cannot set settings permissions: " + why;
        }
        return false;
    }
    if (::fsync(fd) != 0) {
        const std::string why = std::strerror(errno);
        ::close(fd);
        ::unlink(tmp.c_str());
        if (error) {
            *error = "failed to flush settings: " + why;
        }
        return false;
    }
    if (::close(fd) != 0) {
        const std::string why = std::strerror(errno);
        ::unlink(tmp.c_str());
        if (error) {
            *error = "failed to close settings: " + why;
        }
        return false;
    }
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        if (error) {
            *error = "cannot replace settings file";
        }
        return false;
    }
    return true;
}

bool SettingsStore::update(const std::function<void(model::Settings&)>& mutate, std::string* error) {
    mutate(settings_);
    return save(error);
}

} // namespace app
