#include "art_dto.h"

#include "json_util.h"

#include <cJSON.h>

namespace model {

namespace {

std::string join_reasons(const cJSON* reasons) {
    std::string out;
    if (!cJSON_IsArray(reasons)) {
        return out;
    }
    const int count = cJSON_GetArraySize(reasons);
    for (int i = 0; i < count; ++i) {
        const cJSON* item = cJSON_GetArrayItem(reasons, i);
        if (!item) {
            continue;
        }
        if (!out.empty()) {
            out += ", ";
        }
        if (cJSON_IsString(item)) {
            out += item->valuestring ? item->valuestring : "";
        } else {
            out += json_print_compact(item);
        }
    }
    return out;
}

std::string compact_json_of(const cJSON* item) {
    if (!item) {
        return "";
    }
    return json_print_compact(item);
}

bool set_error(std::string* err, const std::string& message) {
    if (err) {
        *err = message;
    }
    return false;
}

TaskDto parse_task_object(const cJSON* obj) {
    TaskDto task;
    task.id = json_id(cJSON_GetObjectItem(obj, "id"));
    task.name = get_string(obj, "name");
    task.description = get_string(obj, "description");
    task.goal = get_string(obj, "goal");
    task.status = get_string(obj, "status");
    task.created_at = get_string(obj, "created_at");
    task.completed_at = get_string(obj, "completed_at");
    task.last_activity_unix = get_int64(obj, "last_activity_unix");
    task.paused = get_bool(obj, "paused");
    task.queued = get_bool(obj, "queued");
    task.active = get_bool(obj, "active");
    task.in_flight = get_bool(obj, "in_flight");
    task.stalled = get_bool(obj, "stalled");
    task.goals_total = get_int64(obj, "goals_total");
    task.goals_met = get_int64(obj, "goals_met");
    task.engine_mode = get_string(obj, "engine_mode");
    task.tokens = get_int64(obj, "tokens");
    task.llm_rotate = get_bool(obj, "llm_rotate");
    task.active_llm_profile_id = json_id(cJSON_GetObjectItem(obj, "active_llm_profile_id"));
    task.llm_failover_state = get_string(obj, "llm_failover_state");
    task.coverage_enabled = get_bool(obj, "coverage_enabled");
    task.task_mode = get_string(obj, "task_mode");
    // Missing turbo/target_gate in a task DTO default to false (display only).
    task.target_gate = get_bool(obj, "target_gate");
    task.turbo = get_bool(obj, "turbo");

    const cJSON* findings = cJSON_GetObjectItem(obj, "findings");
    if (findings) {
        task.findings_critical = get_int(findings, "critical");
        task.findings_high = get_int(findings, "high");
        task.findings_medium = get_int(findings, "medium");
        task.findings_low = get_int(findings, "low");
    }

    const cJSON* profile_ids = cJSON_GetObjectItem(obj, "llm_profile_ids");
    if (cJSON_IsArray(profile_ids)) {
        const int count = cJSON_GetArraySize(profile_ids);
        for (int i = 0; i < count; ++i) {
            const cJSON* item = cJSON_GetArrayItem(profile_ids, i);
            if (!item) {
                continue;
            }
            if (cJSON_IsString(item)) {
                task.llm_profile_ids.push_back(item->valuestring ? item->valuestring : "");
            } else if (cJSON_IsNumber(item)) {
                task.llm_profile_ids.push_back(json_print_compact(item));
            }
        }
    }

    const cJSON* planning = cJSON_GetObjectItem(obj, "planning");
    if (planning) {
        task.planning_state = get_string(planning, "state");
        task.planning_reason = get_string(planning, "reason");
        task.planning_next_check_at = get_int64(planning, "next_check_at");
    }
    return task;
}

PendingDto parse_pending_object(const cJSON* obj) {
    PendingDto pending;
    pending.id = json_id(cJSON_GetObjectItem(obj, "id"));
    pending.task_id = json_id(cJSON_GetObjectItem(obj, "task_id"));
    pending.agent_name = get_string(obj, "agent_name");
    pending.tool_name = get_string(obj, "tool_name");
    pending.status = get_string(obj, "status");
    pending.reason = get_string(obj, "reason");
    pending.decision_source = get_string(obj, "decision_source");
    pending.decided_by = get_string(obj, "decided_by");
    pending.created_at = get_string(obj, "created_at");

    const cJSON* tool_input = cJSON_GetObjectItem(obj, "tool_input");
    if (tool_input) {
        pending.tool_input_json = json_print_compact(tool_input);
    }

    const cJSON* risk = cJSON_GetObjectItem(obj, "risk");
    if (risk) {
        pending.risk.score = get_int(risk, "score");
        pending.risk.level = get_string(risk, "level");
        pending.risk.reasons.clear();
        const cJSON* reasons = cJSON_GetObjectItem(risk, "reasons");
        if (cJSON_IsArray(reasons)) {
            const int count = cJSON_GetArraySize(reasons);
            for (int i = 0; i < count; ++i) {
                const cJSON* item = cJSON_GetArrayItem(reasons, i);
                if (item && cJSON_IsString(item) && item->valuestring) {
                    pending.risk.reasons.push_back(item->valuestring);
                }
            }
        }
    }
    return pending;
}

FindingDto parse_finding_object(const cJSON* obj) {
    FindingDto finding;
    finding.id = json_id(cJSON_GetObjectItem(obj, "id"));
    finding.name = get_string(obj, "name");
    finding.vulnclass = get_string(obj, "vulnclass");
    finding.severity = get_string(obj, "severity");
    finding.status = get_string(obj, "status");
    finding.report_state = get_string(obj, "report_state");
    finding.verification_status = get_string(obj, "verification_status");
    finding.poe_level = get_string(obj, "poe_level");
    finding.summary = get_string(obj, "summary");
    finding.description = get_string(obj, "description");
    finding.task_id = json_id(cJSON_GetObjectItem(obj, "task_id"));
    // ARTEX findings carry `assets[]` (strings or {name/ip/url} objects); older
    // fixtures use a scalar `asset`. Show the first asset (comma list if many).
    finding.asset = get_string(obj, "asset");
    if (finding.asset.empty()) {
        const cJSON* assets = cJSON_GetObjectItem(obj, "assets");
        if (cJSON_IsArray(assets)) {
            const int count = cJSON_GetArraySize(assets);
            for (int i = 0; i < count; ++i) {
                const cJSON* item = cJSON_GetArrayItem(assets, i);
                std::string label;
                if (cJSON_IsString(item) && item->valuestring) {
                    label = item->valuestring;
                } else if (cJSON_IsObject(item)) {
                    label = get_string(item, "name", get_string(item, "ip", get_string(item, "url", "")));
                }
                if (label.empty()) {
                    continue;
                }
                if (!finding.asset.empty()) {
                    finding.asset += ", ";
                }
                finding.asset += label;
            }
        }
    }
    finding.confidence = get_double(obj, "confidence");
    const cJSON* evidence = cJSON_GetObjectItem(obj, "evidence");
    if (evidence) {
        finding.evidence_json = json_print_compact(evidence);
    }
    return finding;
}

ActivityDto parse_activity_object(const cJSON* obj) {
    ActivityDto activity;
    activity.seq = get_int64(obj, "seq");
    activity.id = json_id(cJSON_GetObjectItem(obj, "id"));
    if (activity.id.empty() && activity.seq > 0) {
        activity.id = std::to_string(activity.seq);
    }
    activity.kind = get_string(obj, "kind");
    activity.session = get_string(obj, "session");
    if (activity.session.empty()) {
        activity.session = get_string(obj, "worker");
    }
    activity.text = get_string(obj, "text");
    if (activity.text.empty()) {
        activity.text = get_string(obj, "summary");
    }
    if (activity.text.empty()) {
        activity.text = get_string(obj, "tool");
    }
    activity.detail = get_string(obj, "detail");
    activity.created_at = get_int64(obj, "created_at");
    return activity;
}

LlmProfileDto parse_profile_object(const cJSON* obj) {
    LlmProfileDto profile;
    profile.id = json_id(cJSON_GetObjectItem(obj, "id"));
    profile.name = get_string(obj, "name");
    profile.format = get_string(obj, "format");
    profile.model = get_string(obj, "model");
    profile.base_url = get_string(obj, "base_url");
    profile.context_window_k = get_int(obj, "context_window_k");
    profile.thinking_type = get_string(obj, "thinking_type");
    profile.reasoning_effort = get_string(obj, "reasoning_effort");
    profile.streaming = get_bool(obj, "streaming");
    profile.max_tokens = get_int(obj, "max_tokens");
    profile.request_timeout_seconds = get_int(obj, "request_timeout_seconds");
    profile.priority = get_int(obj, "priority");
    profile.pool_exclude = get_bool(obj, "pool_exclude");
    profile.is_default = get_bool(obj, "is_default") || get_bool(obj, "active");
    return profile;
}

// Collects array items into out; strings are preserved verbatim.
template <typename ParseFn>
void collect_array_items(const cJSON* arr, std::vector<PendingDto>&) {}

}  // namespace

std::string PendingDto::summary_text() const {
    auto key_value = [this](const char* key) -> std::string {
        cJSON* root = nullptr;
        if (!json_parse(tool_input_json, &root)) {
            return "";
        }
        const std::string value = get_string(root, key);
        cJSON_Delete(root);
        return value;
    };
    for (const char* key : {"command", "url", "target"}) {
        const std::string value = key_value(key);
        if (!value.empty()) {
            return value;
        }
    }
    // Truncated compact JSON fallback (<=80 chars, ellipsis when cut).
    if (tool_input_json.size() <= 80) {
        return tool_input_json;
    }
    return tool_input_json.substr(0, 77) + "\xe2\x80\xa6";  // 77 bytes + 3-byte ellipsis = 80
}

std::optional<TaskListDto> parse_task_list(const std::string& json_text, std::string* err) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        set_error(err, "tasks: invalid JSON");
        return std::nullopt;
    }
    const cJSON* tasks = cJSON_GetObjectItem(root, "tasks");
    if (!cJSON_IsArray(tasks)) {
        cJSON_Delete(root);
        set_error(err, "tasks: missing 'tasks' array");
        return std::nullopt;
    }
    TaskListDto list;
    const int count = cJSON_GetArraySize(tasks);
    list.tasks.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        const cJSON* item = cJSON_GetArrayItem(tasks, i);
        if (item) {
            list.tasks.push_back(parse_task_object(item));
        }
    }
    list.active = json_id(cJSON_GetObjectItem(root, "active"));
    cJSON_Delete(root);
    return list;
}

std::optional<TaskDto> parse_task(const std::string& json_text, std::string* err) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        set_error(err, "task: invalid JSON");
        return std::nullopt;
    }
    TaskDto task = parse_task_object(root);
    cJSON_Delete(root);
    return task;
}

std::optional<std::vector<PendingDto>> parse_pending_list(const std::string& json_text, std::string* err) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        set_error(err, "pending: invalid JSON");
        return std::nullopt;
    }
    const cJSON* pending = cJSON_GetObjectItem(root, "pending");
    if (!cJSON_IsArray(pending)) {
        cJSON_Delete(root);
        set_error(err, "pending: missing 'pending' array");
        return std::nullopt;
    }
    std::vector<PendingDto> out;
    const int count = cJSON_GetArraySize(pending);
    out.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        const cJSON* item = cJSON_GetArrayItem(pending, i);
        if (item) {
            out.push_back(parse_pending_object(item));
        }
    }
    cJSON_Delete(root);
    return out;
}

std::optional<PendingDto> parse_pending_one(const std::string& json_text, std::string* err) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        set_error(err, "pending: invalid JSON");
        return std::nullopt;
    }
    PendingDto pending = parse_pending_object(root);
    cJSON_Delete(root);
    return pending;
}

std::optional<std::vector<FindingDto>> parse_finding_list(const std::string& json_text, std::string* err) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        set_error(err, "findings: invalid JSON");
        return std::nullopt;
    }
    std::vector<FindingDto> out;
    if (cJSON_IsArray(root)) {
        const int count = cJSON_GetArraySize(root);
        out.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            const cJSON* item = cJSON_GetArrayItem(root, i);
            if (item) {
                out.push_back(parse_finding_object(item));
            }
        }
    } else {
        const cJSON* items = cJSON_GetObjectItem(root, "items");
        if (!cJSON_IsArray(items)) {
            cJSON_Delete(root);
            set_error(err, "findings: missing 'items' array");
            return std::nullopt;
        }
        const int count = cJSON_GetArraySize(items);
        out.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            const cJSON* item = cJSON_GetArrayItem(items, i);
            if (item) {
                out.push_back(parse_finding_object(item));
            }
        }
    }
    cJSON_Delete(root);
    return out;
}

std::optional<FindingDto> parse_finding(const std::string& json_text, std::string* err) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        set_error(err, "finding: invalid JSON");
        return std::nullopt;
    }
    FindingDto finding = parse_finding_object(root);
    cJSON_Delete(root);
    return finding;
}

std::optional<ActivityListDto> parse_activity_list(const std::string& json_text, std::string* err) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        set_error(err, "activity: invalid JSON");
        return std::nullopt;
    }
    const cJSON* items = cJSON_GetObjectItem(root, "items");
    if (!cJSON_IsArray(items)) {
        cJSON_Delete(root);
        set_error(err, "activity: missing 'items' array");
        return std::nullopt;
    }
    ActivityListDto list;
    const int count = cJSON_GetArraySize(items);
    list.items.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        const cJSON* item = cJSON_GetArrayItem(items, i);
        if (item) {
            list.items.push_back(parse_activity_object(item));
        }
    }
    list.cursor = json_id(cJSON_GetObjectItem(root, "cursor"));
    cJSON_Delete(root);
    return list;
}

std::optional<std::vector<LlmProfileDto>> parse_profiles(const std::string& json_text, std::string* err) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        set_error(err, "profiles: invalid JSON");
        return std::nullopt;
    }
    std::vector<LlmProfileDto> out;
    const cJSON* profiles = cJSON_GetObjectItem(root, "profiles");
    if (cJSON_IsArray(profiles)) {
        const int count = cJSON_GetArraySize(profiles);
        out.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            const cJSON* item = cJSON_GetArrayItem(profiles, i);
            if (item) {
                out.push_back(parse_profile_object(item));
            }
        }
    } else if (cJSON_IsArray(root)) {
        const int count = cJSON_GetArraySize(root);
        out.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            const cJSON* item = cJSON_GetArrayItem(root, i);
            if (item) {
                out.push_back(parse_profile_object(item));
            }
        }
    } else {
        cJSON_Delete(root);
        set_error(err, "profiles: missing 'profiles' array");
        return std::nullopt;
    }
    cJSON_Delete(root);
    return out;
}

std::optional<HealthDto> parse_health(const std::string& json_text, std::string* err) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        set_error(err, "health: invalid JSON");
        return std::nullopt;
    }
    HealthDto health;
    health.ok = get_bool(root, "ok");
    health.service = get_string(root, "service");
    health.version = get_string(root, "version");
    const cJSON* isolation = cJSON_GetObjectItem(root, "isolation");
    if (isolation) {
        health.isolation_mode = get_string(isolation, "mode");
        health.isolation_reason = get_string(isolation, "reason");
    }
    cJSON_Delete(root);
    return health;
}

}  // namespace model