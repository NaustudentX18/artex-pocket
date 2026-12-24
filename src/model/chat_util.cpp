#include "chat_util.h"

#include "json_util.h"

#include <cJSON.h>

namespace model {

namespace {
bool blank_message(const std::string& message) {
    for (unsigned char c : message) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            return false;
        }
    }
    return true;
}
}  // namespace

std::string build_chat_body(const std::string& message) {
    if (blank_message(message)) {
        return "";
    }
    return "{\"message\":\"" + json_escape(message) + "\"}";
}

std::string build_chat_body(const std::string& message, const std::string& attachments_json_array) {
    if (blank_message(message)) {
        return "";
    }
    if (attachments_json_array.empty()) {
        return "{\"message\":\"" + json_escape(message) + "\"}";
    }
    cJSON* arr = nullptr;
    if (!json_parse(attachments_json_array, &arr)) {
        return "";
    }
    const bool is_array = cJSON_IsArray(arr);
    const std::string normalized = json_print_compact(arr);
    cJSON_Delete(arr);
    if (!is_array) {
        return "";
    }
    return "{\"message\":\"" + json_escape(message) + "\",\"attachments\":" + normalized + "}";
}

std::string build_chat_url(const std::string& task_id) {
    return "/api/chat?task=" + url_encode(task_id);
}

std::string build_report_url(const std::string& task_id) {
    return "/api/report?task=" + url_encode(task_id);
}

}  // namespace model