#include "task_actions.h"

#include "json_util.h"

#include <cJSON.h>

namespace model {

namespace {

std::string escape(const std::string& s) {
    return json_escape(s);
}

}  // namespace

std::string build_create_task_body(const std::string& goal,
                                   const std::string& description,
                                   const std::vector<long long>& profile_ids,
                                   const TaskOptions& options) {
    std::string ids_json = "[";
    for (size_t i = 0; i < profile_ids.size(); ++i) {
        if (i) {
            ids_json += ",";
        }
        ids_json += std::to_string(profile_ids[i]);
    }
    ids_json += "]";

    // turbo omitted/null/true means ON server-side, so always emit an
    // explicit boolean; the default is OFF for safety.
    const bool turbo = options.explicit_turbo ? true : false;
    const bool target_gate = options.target_gate;

    return "{\"name\":\"\",\"description\":\"" + escape(description) + "\",\"goal\":\"" + escape(goal) +
           "\",\"llm_profile_ids\":" + ids_json + ",\"llm_rotate\":false,\"source_task_ids\":[],"
           "\"company_ids\":[],\"timeout_seconds\":" + std::to_string(options.timeout_seconds) +
           ",\"seed_first_intent\":" + (options.seed_first_intent ? "true" : "false") +
           ",\"plan_heartbeat_seconds\":0,\"coverage_enabled\":" +
           (options.coverage_enabled ? "true" : "false") + ",\"task_mode\":\"" + escape(options.task_mode) +
           "\",\"intercept_rules\":[],\"credentials\":[],\"target_gate\":" +
           (target_gate ? "true" : "false") + ",\"turbo\":" + (turbo ? "true" : "false") + "}";
}

std::string build_control_body(const std::string& action) {
    return "{\"action\":\"" + json_escape(action) + "\"}";
}

std::string build_llm_chain_body(const std::vector<long long>& ids, long long active_id, bool rotate) {
    std::string ids_json = "[";
    for (size_t i = 0; i < ids.size(); ++i) {
        if (i) {
            ids_json += ",";
        }
        ids_json += std::to_string(ids[i]);
    }
    ids_json += "]";
    std::string active_json = "null";
    if (active_id >= 0) {
        active_json = std::to_string(active_id);
    }
    return "{\"llm_profile_ids\":" + ids_json + ",\"active_llm_profile_id\":" + active_json +
           ",\"llm_rotate\":" + (rotate ? "true" : "false") + "}";
}

std::string build_extend_body(int seconds) {
    return "{\"seconds\":" + std::to_string(seconds) + "}";
}

std::string build_delete_task_body(bool delete_assets, bool delete_traffic, bool delete_files, bool delete_findings) {
    return "{\"delete_assets\":" + std::string(delete_assets ? "true" : "false") +
           ",\"delete_traffic\":" + std::string(delete_traffic ? "true" : "false") +
           ",\"delete_files\":" + std::string(delete_files ? "true" : "false") +
           ",\"delete_findings\":" + std::string(delete_findings ? "true" : "false") + "}";
}

std::string build_patch_task_body(const std::string& key, bool value) {
    return "{\"" + json_escape(key) + "\":" + std::string(value ? "true" : "false") + "}";
}

}  // namespace model