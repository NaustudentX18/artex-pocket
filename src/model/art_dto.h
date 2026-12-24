#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct cJSON;

namespace model {

struct RiskDto {
    int score = 0;
    std::string level;  // raw server level; empty when absent
    std::vector<std::string> reasons;
};

struct TaskDto {
    std::string id;
    std::string name;
    std::string description;
    std::string goal;
    std::string status;
    std::string created_at;
    std::string completed_at;
    long long last_activity_unix = 0;
    bool paused = false;
    bool queued = false;
    bool active = false;
    bool in_flight = false;
    int findings_critical = 0;
    int findings_high = 0;
    int findings_medium = 0;
    int findings_low = 0;
    bool stalled = false;
    long long goals_total = 0;
    long long goals_met = 0;
    std::string engine_mode;
    long long tokens = 0;
    std::vector<std::string> llm_profile_ids;  // stringified ids
    bool llm_rotate = false;
    std::string active_llm_profile_id;
    std::string llm_failover_state;
    bool coverage_enabled = false;
    std::string task_mode;
    bool target_gate = false;  // display default when absent: false
    bool turbo = false;        // display default when absent: false
    std::string planning_state;
    std::string planning_reason;
    long long planning_next_check_at = 0;
};

struct TaskListDto {
    std::vector<TaskDto> tasks;
    std::string active;  // id of the active task, empty when none
};

struct PendingDto {
    std::string id;
    std::string task_id;
    std::string agent_name;
    std::string tool_name;
    std::string tool_input_json;  // compact JSON text of the tool_input object
    std::string status;
    std::string reason;
    RiskDto risk;
    std::string decision_source;
    std::string decided_by;
    std::string created_at;

    // Best-effort one-line summary: command/url/target key from tool_input
    // when present, otherwise truncated compact JSON (<=80 chars).
    std::string summary_text() const;
};

struct FindingDto {
    std::string id;
    std::string name;
    std::string vulnclass;
    std::string severity;        // critical|high|medium|low|info
    std::string status;
    std::string report_state;
    std::string verification_status;
    std::string poe_level;
    std::string summary;
    std::string description;
    std::string task_id;
    std::string asset;
    std::string evidence_json;   // compact JSON text of the evidence array
    double confidence = 0.0;
};

struct FindingListDto {
    std::vector<FindingDto> items;
    long long total = 0;
    long long page = 0;
    long long page_size = 0;
};

struct ActivityDto {
    std::string id;
    std::string kind;
    std::string session;
    std::string text;
    std::string detail;
    long long created_at = 0;
    long long seq = 0;
};

struct ActivityListDto {
    std::vector<ActivityDto> items;
    std::string cursor;
};

struct LlmProfileDto {
    std::string id;  // stringified
    std::string name;
    std::string format;
    std::string model;
    std::string base_url;
    int context_window_k = 0;
    std::string thinking_type;
    std::string reasoning_effort;
    bool streaming = false;
    int max_tokens = 0;
    int request_timeout_seconds = 0;
    int priority = 0;
    bool pool_exclude = false;
    bool is_default = false;  // is_default OR active flag from server
};

struct HealthDto {
    bool ok = false;
    std::string service;
    std::string version;
    std::string isolation_mode;
    std::string isolation_reason;
};

std::optional<TaskListDto> parse_task_list(const std::string& json_text, std::string* err);
std::optional<TaskDto> parse_task(const std::string& json_text, std::string* err);
std::optional<std::vector<PendingDto>> parse_pending_list(const std::string& json_text, std::string* err);
std::optional<PendingDto> parse_pending_one(const std::string& json_text, std::string* err);
std::optional<std::vector<FindingDto>> parse_finding_list(const std::string& json_text, std::string* err);
std::optional<FindingDto> parse_finding(const std::string& json_text, std::string* err);
std::optional<ActivityListDto> parse_activity_list(const std::string& json_text, std::string* err);
std::optional<std::vector<LlmProfileDto>> parse_profiles(const std::string& json_text, std::string* err);
std::optional<HealthDto> parse_health(const std::string& json_text, std::string* err);

}  // namespace model