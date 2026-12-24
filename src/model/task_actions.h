#pragma once

#include <string>
#include <vector>

namespace model {

struct TaskOptions {
    bool explicit_turbo = false;
    bool target_gate = true;
    bool coverage_enabled = true;
    bool seed_first_intent = false;
    int timeout_seconds = 600;
    std::string task_mode = "goal";
};

// Builds the POST /api/tasks body. Always emits explicit booleans for the
// safety-relevant fields (turbo, target_gate, llm_rotate, coverage_enabled).
std::string build_create_task_body(const std::string& goal,
                                   const std::string& description,
                                   const std::vector<long long>& profile_ids,
                                   const TaskOptions& options);

// POST /api/tasks/{id}/control {"action": ...}
std::string build_control_body(const std::string& action);

// PUT /api/tasks/{id}/llm body; active_id < 0 emits null.
std::string build_llm_chain_body(const std::vector<long long>& ids, long long active_id, bool rotate = false);

// POST /api/tasks/{id}/extend {"seconds": n}
std::string build_extend_body(int seconds);

// DELETE /api/tasks/{id} body flags.
std::string build_delete_task_body(bool delete_assets, bool delete_traffic, bool delete_files, bool delete_findings);

// PATCH /api/tasks/{id} body for a single boolean key (target_gate|turbo).
std::string build_patch_task_body(const std::string& key, bool value);

}  // namespace model