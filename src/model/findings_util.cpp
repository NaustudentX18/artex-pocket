#include "findings_util.h"

#include "json_util.h"

namespace model {

std::string build_findings_query(const std::string& severity,
                                 const std::string& status,
                                 const std::string& verification_status,
                                 const std::string& task_id,
                                 const std::string& q,
                                 int page,
                                 int limit) {
    std::string out;
    auto add = [&out](const char* key, const std::string& value) {
        if (value.empty()) {
            return;
        }
        if (!out.empty()) {
            out += "&";
        }
        out += key;
        out += "=";
        out += url_encode(value);
    };
    add("severity", severity);
    add("status", status);
    add("verification_status", verification_status);
    add("task_id", task_id);
    add("q", q);
    if (page > 0) {
        if (!out.empty()) {
            out += "&";
        }
        out += "page=" + std::to_string(page);
    }
    if (limit > 0) {
        if (!out.empty()) {
            out += "&";
        }
        out += "limit=" + std::to_string(limit);
    }
    return out;
}

std::string build_findings_export_url(const std::string& format, const std::string& scope) {
    return "/api/exploration/findings/export?format=" + url_encode(format) + "&scope=" + url_encode(scope);
}

}  // namespace model