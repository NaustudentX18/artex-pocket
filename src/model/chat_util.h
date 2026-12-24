#pragma once

#include <string>

namespace model {

// POST /api/chat?task=<id> body. Message must be non-empty; returns "" when
// empty. Optional attachments must be valid JSON array text.
std::string build_chat_body(const std::string& message);
std::string build_chat_body(const std::string& message, const std::string& attachments_json_array);

// Chat endpoint URL for a task: /api/chat?task=<encoded id>.
std::string build_chat_url(const std::string& task_id);

// Report endpoint URL for a task: /api/report?task=<encoded id>.
std::string build_report_url(const std::string& task_id);

}  // namespace model