// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "platform/http_client.h"
#include "platform/sse_client.h"
#include "model/activity_store.h"
#include "model/art_dto.h"
#include "model/settings.h"
#include "model/task_actions.h"
#include "app/settings_store.h"

#include <functional>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <vector>

namespace viewmodel {

enum class ConnState { Disconnected, Checking, NeedsLogin, Authenticated, Error };

struct TrafficRow {
    std::string id, method, host, path, url, status, time;
};

struct TrafficDetail {
    std::string id, method, url, status;
    std::string request_headers, request_body;
    std::string response_headers, response_body;
    bool loaded = false;
};

struct ChatLine {
    bool mine = false;
    std::string text;
};

class AppViewModel {
public:
    explicit AppViewModel(std::string settings_path = "");
    ~AppViewModel();

    // UI-thread drain of async callbacks from HTTP/SSE threads.
    void drain();

    // Clears all session-scoped (task/chat/report/stream) state. Used by
    // logout() and auth-expiry so the next sign-in starts clean.
    void reset_session_state();

    // Settings
    const model::Settings& settings() const { return settings_; }
    model::Settings& mutable_settings() { return settings_; }
    bool save_settings(std::string* error = nullptr);
    void set_server_url(const std::string& url);
    void set_username(const std::string& username);
    void set_language(const std::string& lang);
    void set_brightness(int percent);

    // Connection
    ConnState state() const { return state_; }
    const std::string& status_message() const { return status_message_; }
    const std::string& error_message() const { return error_message_; }
    void clear_error() { error_message_.clear(); }
    void start();
    void login(const std::string& password);
    void logout();
    void refresh_health();
    void refresh_all();

    // Generic authenticated request (path relative to server_url).
    void request(const std::string& method, const std::string& path, const std::string& body,
                 std::function<void(const platform::HttpResponse&)> cb = nullptr,
                 long timeout_ms = 15000, size_t max_bytes = 1024 * 1024);

    // Cached server state
    const model::HealthDto& health() const { return health_; }
    const std::vector<model::TaskDto>& tasks() const { return tasks_; }
    const std::string& active_task_id() const { return active_task_; }
    const std::vector<model::PendingDto>& pending() const { return pending_; }
    const model::FindingListDto& findings() const { return findings_; }
    const std::vector<model::LlmProfileDto>& profiles() const { return profiles_; }
    const std::string& pool_text() const { return pool_text_; }
    const std::string& profiles_error() const { return profiles_error_; }

    const model::TaskDto& task_detail() const { return task_detail_; }
    bool has_task_detail() const { return has_task_detail_; }
    const std::string& task_goals_text() const { return task_goals_text_; }
    const std::string& task_intents_text() const { return task_intents_text_; }
    const std::string& task_scope_text() const { return task_scope_text_; }
    const std::string& task_coverage_text() const { return task_coverage_text_; }

    model::ActivityStore& activity() { return activity_; }
    const model::ActivityStore& activity() const { return activity_; }
    bool stream_active() const { return stream_active_; }
    const std::string& stream_status() const { return stream_status_; }

    const std::optional<model::FindingDto>& finding_detail() const { return finding_detail_; }
    const std::string& finding_bindings_text() const { return finding_bindings_text_; }
    const std::string& finding_lineage_text() const { return finding_lineage_text_; }
    const std::string& finding_body_text() const { return finding_body_text_; }

    const std::vector<TrafficRow>& traffic() const { return traffic_; }
    const TrafficDetail& traffic_detail() const { return traffic_detail_; }
    int traffic_page() const { return traffic_page_; }
    bool traffic_has_next() const { return traffic_has_next_; }

    const std::string& report_text() const { return report_text_; }
    const std::string& report_saved_path() const { return report_saved_path_; }
    const std::vector<ChatLine>& chat_lines() const { return chat_lines_; }
    bool chat_busy() const { return chat_busy_; }
    const std::string& chat_status_note() const { return chat_status_note_; }
    // Set when the chat endpoint answered 409 (agent busy): the message was not
    // delivered. The sequence number changes on every such answer so the UI can
    // restore the operator's draft exactly once.
    int chat_undelivered_seq() const { return chat_undelivered_seq_; }
    const std::string& chat_undelivered_message() const { return chat_undelivered_message_; }

    const std::string& system_skills_text() const { return system_skills_text_; }
    const std::string& system_mcp_text() const { return system_mcp_text_; }
    const std::string& system_logs_text() const { return system_logs_text_; }
    const std::string& system_pool_state_text() const { return pool_text_; }
    const std::string& skills_text() const { return system_skills_text_; }

    struct CommandCenter {
        std::string engine = "idle";
        long long tokens = 0;
        long long findings_open = 0;
        long long findings_critical = 0;
        long long findings_high = 0;
        long long findings_medium = 0;
        long long findings_low = 0;
        int ungated = 0;
        int turbo_open = 0;
        bool traffic_enabled = false;
        bool loaded = false;
    };
    const CommandCenter& command() const { return command_; }
    void refresh_command();

    // Data refresh actions
    void refresh_tasks();
    void refresh_pending();
    void refresh_findings(const std::string& severity = "", const std::string& status = "",
                          const std::string& verification = "", const std::string& q = "", int page = 1);
    void refresh_profiles();
    void refresh_pool();
    void refresh_task_detail(const std::string& id);
    void refresh_task_extras(const std::string& id);
    void refresh_activity_history(const std::string& task_id);
    void start_activity_stream(const std::string& task_id);
    void stop_activity_stream();
    void refresh_finding_detail(const std::string& id, const std::string& context_task = "");
    void refresh_finding_bindings(const std::string& id);
    void refresh_finding_traffic_body(const std::string& finding_id, const std::string& binding_id, const std::string& side);
    void refresh_finding_lineage(const std::string& id);
    void refresh_traffic(const std::string& host = "", const std::string& method = "",
                         const std::string& q = "", int page = 0);
    void refresh_traffic_exchange(const std::string& id);
    void refresh_system();

    // Mutations
    void create_task(const std::string& goal, const std::string& description,
                     const std::vector<long long>& profile_ids, const model::TaskOptions& options,
                     std::function<void(bool, const std::string&)> done = nullptr);
    void task_action(const std::string& id, const std::string& action);
    void task_extend(const std::string& id, int seconds);
    void task_patch(const std::string& id, const std::string& key, bool value);
    void task_delete(const std::string& id);
    void task_set_llm(const std::string& id, const std::vector<long long>& profile_ids, long long active_id);
    void decide_pending(const std::string& id, const std::string& decision, bool allow_egress,
                        std::function<void(bool, const std::string&)> done = nullptr);
    void batch_decide(const std::vector<std::string>& ids, const std::string& decision, bool allow_egress,
                      std::function<void(bool, const std::string&)> done = nullptr);
    void always_allow(const std::string& id);
    void patch_finding(const std::string& id, const std::string& key, const std::string& value);
    void retest_finding(const std::string& id, const std::string& notes);
    void deepen_finding(const std::string& id, const std::string& description);
    void delete_finding(const std::string& id);
    void replay_traffic(const std::string& exchange_id);
    void add_scope(const std::string& task_id, const std::string& kind, const std::string& value);
    void send_chat(const std::string& task_id, const std::string& message);
    void stop_chat(const std::string& task_id);
    void fetch_report(const std::string& task_id);
    bool save_report(const std::string& task_id);
    void set_active_profile(const std::string& id);
    void reset_pool(const std::string& id);

    // Server info
    int revision() const { return revision_; }
    void touch() { ++revision_; }
    void set_error(const std::string& message);

    // Demo fixtures for the screenshot harness / offline simulator.
    void load_demo(int view_id = 0);

private:
    void enqueue(std::function<void()> fn);
    void handle_auth_expired();
    void set_state(ConnState state, const std::string& message = "");
    void add_chat_line(bool mine, const std::string& text);
    void refresh_chat_status(const std::string& task_id);

    app::SettingsStore store_;
    model::Settings settings_;
    platform::HttpClient http_;
    platform::SseClient sse_;
    // Order matters for destruction: inbox_ must outlive http_/sse_ because
    // their worker threads dispatch callbacks into it. Destroying in reverse
    // declaration order means http_/sse_ (declared after) go first.
    std::mutex inbox_mutex_;
    std::queue<std::function<void()>> inbox_;
    ConnState state_ = ConnState::Disconnected;
    std::string status_message_;
    std::string error_message_;
    int revision_ = 0;
    bool shutting_down_ = false;
    unsigned long stream_generation_ = 0;

    model::HealthDto health_;
    std::vector<model::TaskDto> tasks_;
    std::string active_task_;
    std::vector<model::PendingDto> pending_;
    model::FindingListDto findings_;
    std::vector<model::LlmProfileDto> profiles_;
    std::string profiles_error_;
    std::string pool_text_;

    model::TaskDto task_detail_;
    bool has_task_detail_ = false;
    std::string task_goals_text_, task_intents_text_, task_scope_text_, task_coverage_text_;

    model::ActivityStore activity_;
    bool stream_active_ = false;
    std::string stream_status_;
    std::string stream_task_id_;
    long stream_cursor_ = 0;

    std::optional<model::FindingDto> finding_detail_;
    std::string finding_bindings_text_, finding_lineage_text_, finding_body_text_;

    std::vector<TrafficRow> traffic_;
    TrafficDetail traffic_detail_;
    int traffic_page_ = 0;
    bool traffic_has_next_ = false;

    std::string report_text_;
    std::string report_saved_path_;
    std::vector<ChatLine> chat_lines_;
    bool chat_busy_ = false;
    std::string chat_status_note_;
    int chat_undelivered_seq_ = 0;
    std::string chat_undelivered_message_;

    std::string system_skills_text_, system_mcp_text_, system_logs_text_;
    CommandCenter command_;
};

} // namespace viewmodel
