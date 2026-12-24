// SPDX-License-Identifier: AGPL-3.0-only
#include "task_workspace.h"

#include "json_util.h"

namespace model {

std::string build_goal_body(const std::string& text, const std::string& vulnclass) {
    return "{\"text\":\"" + json_escape(text) + "\",\"vulnclass\":\"" + json_escape(vulnclass) + "\"}";
}

bool goal_text_ok(const std::string& text) {
    return text.size() >= 80;
}

std::string build_intent_control_body(const std::string& action, const std::string& reason,
                                      const std::string& mode) {
    return "{\"action\":\"" + json_escape(action) + "\",\"reason\":\"" + json_escape(reason) +
           "\",\"mode\":\"" + json_escape(mode) + "\"}";
}

std::string build_coverage_waive_body(const std::string& surface, const std::string& risk_area,
                                      const std::string& actor, const std::string& reason,
                                      std::string* error) {
    if (reason.empty()) {
        if (error != nullptr) {
            *error = "reason required";
        }
        return "";
    }
    return "{\"cells\":[{\"surface\":\"" + json_escape(surface) + "\",\"risk_area\":\"" +
           json_escape(risk_area) + "\",\"actor\":\"" + json_escape(actor) +
           "\"}],\"reason\":\"" + json_escape(reason) + "\"}";
}

std::string build_retarget_body(const std::string& old_host, const std::string& new_base_url) {
    return "{\"old_host\":\"" + json_escape(old_host) + "\",\"new_base_url\":\"" +
           json_escape(new_base_url) + "\"}";
}

}  // namespace model