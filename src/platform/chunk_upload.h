// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <functional>
#include <string>

namespace platform {

// Largest single capture ARTEX accepts (combined upload limit).
constexpr long long kMaxUploadBytes = 512LL * 1024 * 1024;

// Chunk size requested from the server in /api/uploads/init.
constexpr long long kDefaultChunkBytes = 4LL * 1024 * 1024;

struct UploadResult {
    bool ok{false};
    long http_status{0};        // status of the last request
    std::string error;          // why the flow stopped; empty on success
    std::string attachment_json; // compact JSON attachment returned by /api/chat/upload
    std::string sha256;         // hex SHA-256 of the uploaded file
    int chunks{0};              // uploaded files (1 after success)
};

struct UploadCallbacks {
    // Percent 0..100, never decreasing, 100 once the upload is complete.
    std::function<void(int)> on_progress;
};

// Uploads one capture to a task's chat scope and (optionally) asks the task's
// main agent to analyze it (ARTEX v0.7.2 endpoints):
//   POST /api/chat/upload?scope=task&id=<task_id>  multipart field "file"
//        -> {attachments:[{name,path,size,abs}]}
//   POST /api/chat?task=<id>                {message, attachments:[attachment]}
// Any non-2xx response stops the flow with the status and body in `error`.
UploadResult upload_capture_and_chat(const std::string& base_url, const std::string& token,
                                     const std::string& task_id, const std::string& file_path,
                                     const std::string& kind, const std::string& filename,
                                     bool send_chat = true, const UploadCallbacks& callbacks = {});

// Lower-case hex SHA-256 of `data`.
std::string sha256_hex(const std::string& data);

// Lower-case hex SHA-256 of a file, read in fixed-size blocks; "" on failure.
std::string sha256_file_hex(const std::string& path);

} // namespace platform
