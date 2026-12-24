// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "model/field_capture.h"

#include <string>
#include <vector>

namespace platform {

// Per-user data root ($ARTEX_POCKET_DATA, $XDG_DATA_HOME/artex-pocket or
// ~/.local/share/artex-pocket); captures live in <root>/captures.
std::string data_root_dir();

// Creates `dir` (and parents) when missing. False + error on failure.
bool ensure_dirs(const std::string& dir, std::string* error = nullptr);

// Atomically writes `content` to `path` with 0600 permissions, creating parent
// directories. False + error on failure.
bool write_text_file(const std::string& path, const std::string& content, std::string* error = nullptr);

// Writes a CSV file (RFC 4180 escaping) with a header row.
bool write_csv_file(const std::string& path, const std::vector<std::string>& header,
                    const std::vector<std::vector<std::string>>& rows, std::string* error = nullptr);

// Capture files under one root directory, tracked in <root>/manifest.jsonl
// (one JSON object per line, appended; rewritten atomically on update).
struct CaptureStore {
    explicit CaptureStore(std::string root);

    const std::string& root() const { return root_; }

    // "<root>/<category>/<id>.<extension>" with a fresh id (timestamp + pid);
    // empty + error when the arguments are unsafe or the directory is unusable.
    std::string new_capture_path(const std::string& category, const std::string& kind,
                                 const std::string& extension, std::string* error = nullptr);

    bool write_csv(const std::string& path, const std::vector<std::string>& header,
                   const std::vector<std::vector<std::string>>& rows, std::string* error = nullptr);
    bool write_text(const std::string& path, const std::string& content, std::string* error = nullptr);

    bool append_manifest(const model::CaptureFile& entry, std::string* error = nullptr);

    // Newest first (created_unix, then id); a later line for the same id wins.
    std::vector<model::CaptureFile> list(std::string* error = nullptr) const;

    bool update_synced(const std::string& id, bool synced, const std::string& task_id,
                       std::string* error = nullptr);

    // Deletes the file and its manifest row. An unsynced capture is kept
    // unless `force`.
    bool remove_file(const std::string& id, bool force, std::string* error = nullptr);

    // Drops captures older than `days`; unsynced ones survive unless `force`.
    // Returns how many were removed.
    int prune(int days, long long now_unix, bool force, std::string* error = nullptr);

    // Free bytes on the filesystem holding `dir`; -1 when it cannot be queried.
    long long free_bytes(const std::string& dir) const;

    // Captures refuse to start below this much free space.
    static constexpr long long kMinFreeBytes = 32LL * 1024 * 1024;

private:
    std::string manifest_path() const;
    bool load(std::vector<model::CaptureFile>* entries, std::string* error) const;
    bool rewrite(const std::vector<model::CaptureFile>& entries, std::string* error) const;

    std::string root_;
};

} // namespace platform
