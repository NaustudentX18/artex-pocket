#include "approval_actions.h"

#include <algorithm>
#include <cstdlib>

#include "json_util.h"

namespace model {

std::string build_decide_body(const std::string& decision, bool allow_egress) {
    if (decision != "allowed" && decision != "denied") {
        return "";
    }
    return "{\"decision\":\"" + decision + "\",\"allow_egress\":" + std::string(allow_egress ? "true" : "false") + "}";
}

std::string build_batch_decide_body(const std::vector<std::string>& ids, const std::string& decision, bool allow_egress) {
    if (decision != "allowed" && decision != "denied") {
        return "";
    }
    std::string ids_json = "[";
    bool first = true;
    std::vector<long long> emitted;
    for (const std::string& raw : ids) {
        std::string id = raw;
        size_t begin = id.find_first_not_of(" \t\r\n");
        size_t finish = id.find_last_not_of(" \t\r\n");
        if (begin == std::string::npos) {
            continue;
        }
        id = id.substr(begin, finish - begin + 1);
        if (id.empty()) {
            continue;
        }
        char* endptr = nullptr;
        const long long value = std::strtoll(id.c_str(), &endptr, 10);
        if (endptr == nullptr || *endptr != '\0' || value <= 0) {
            continue;
        }
        if (std::find(emitted.begin(), emitted.end(), value) != emitted.end()) {
            continue;
        }
        emitted.push_back(value);
        if (first) {
            first = false;
        } else {
            ids_json += ",";
        }
        ids_json += std::to_string(value);
    }
    ids_json += "]";
    if (emitted.empty()) {
        return "";
    }
    // Contract (docs/RESEARCH.md): batch-decide {ids[]int64, decision, allow_egress}.
    return "{\"ids\":" + ids_json + ",\"decision\":\"" + json_escape(decision) +
           "\",\"allow_egress\":" + (allow_egress ? "true" : "false") + "}";
}

std::vector<PendingDto> filter_pending_by_task(const std::vector<PendingDto>& pending, const std::string& task_id) {
    if (task_id.empty()) {
        return pending;
    }
    std::vector<PendingDto> out;
    for (const PendingDto& item : pending) {
        if (item.task_id == task_id) {
            out.push_back(item);
        }
    }
    return out;
}

const char* risk_badge_level(int score) {
    if (score >= 80) {
        return "critical";
    }
    if (score >= 60) {
        return "high";
    }
    if (score >= 35) {
        return "medium";
    }
    return "low";
}

}  // namespace model