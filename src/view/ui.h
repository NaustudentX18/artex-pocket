// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "lvgl.h"
#include "viewmodel/app_viewmodel.h"
#include "model/field_capture.h"

#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <string>
#include <utility>
#include <vector>

namespace platform {
class ProcessHandle;
}

namespace view {

class Ui {
public:
    enum class Page {
        Connect, Home, Tasks, TaskDetail, NewTaskGoal, NewTaskDesc, NewTaskProfile, NewTaskConfirm,
        Activity, Approvals, ApprovalDetail, Findings, FindingDetail, Traffic, TrafficDetail,
        Chat, Report, Llm, System, Settings, Field, FieldTool, FieldSync, Text
    };

    explicit Ui(viewmodel::AppViewModel& vm);
    ~Ui();

    void mount();
    void on_tick();
    bool handle_key(uint32_t key, bool long_pressed);
    void goto_view(const std::string& name);
    lv_obj_t* root() const { return root_; }

private:
    struct Row {
        std::string label;
        std::function<void()> action;
        bool enabled = true;
        bool group_header = false;
        // 0 keeps the page default accent; non-zero overrides it (traffic rows
        // carry their HTTP status class colour).
        uint32_t accent = 0;
        // Right-hand slot of the card. Unlike the label it is not clipped to
        // 42 characters, so values that must stay readable (LLM context window)
        // belong here.
        std::string trail;
    };
    enum class InputMode { None, EditField, Confirm };
    enum class FindingsView { List, Groups, Assets };

    void render();
    void render_list(const std::vector<Row>& rows, const std::string& header);
    void draw_task_hero();
    int wizard_active_index() const;
    void draw_wizard_stepper();
    void draw_confirm_pills();
    void render_connect_hero();
    void render_grid(const std::vector<Row>& rows);
    void render_field_hud();
    void render_approval_detail();
    void draw_finding_pills();
    void render_finding_detail();
    void fetch_findings_view(const std::string& path, FindingsView view);
    void render_text(const std::string& title, const std::string& body, const std::string& footer);
    void render_edit_overlay();
    void render_confirm_overlay();
    void clear_content();

    void push(Page page);
    void pop();
    void set_page(Page page);
    void enter_page(Page page);
    void reset_to(Page page);

    bool handle_edit_key(uint32_t key);
    bool handle_confirm_key(uint32_t key);
    bool handle_page_shortcut(uint32_t key);

    void start_edit(const std::string& prompt, const std::string& initial, bool masked,
                    std::function<void(const std::string&)> on_confirm);
    void open_chat_composer(const std::string& initial);
    void ask_confirm(const std::string& message, std::function<void()> action, bool turbo = false);
    void export_to_file(const std::string& prefix, const std::string& body, const std::string& ext);

    void build_rows(std::vector<Row>& rows);
    std::string page_title() const;
    std::string list_header() const;
    std::string text_body_for_page() const;
    std::string text_footer_for_page() const;
    // Body shown by the System > Audit text page. A failed or non-JSON reply
    // still shows what the server sent, capped at 4 KiB.
    std::string audit_body_text(const platform::HttpResponse& response) const;
    std::string task_id() const;
    std::string activity_text() const;
    std::string traffic_detail_text() const;
    std::string chat_text() const;
    void fetch_approval_history();
    void fetch_approval_rules();
    void refresh_current_page();

    // Field mode
    // One background field task (scan, upload, voice upload). Runs on its own
    // thread; the result is applied on the LVGL thread in on_tick() so the UI
    // never blocks behind nmap/iw/btmgmt/curl.
    struct FieldJob {
        std::string kind;        // "wifi_scan" | "ble" | "nmap" | "upload" | "voice"
        bool running = false;
        int progress = -1;       // upload percent, -1 when unknown
        std::string status;      // human text set by the worker
        // Results (worker writes, UI thread reads after done)
        bool ok = false;
        std::string error;
        std::vector<model::WifiObservation> wifi_rows;
        std::vector<model::BleObservation> ble_rows;
        std::vector<model::NmapHost> nmap_hosts;
        std::string capture_path;   // CSV written by the worker
        int percent = 0;
        std::string attachment_name;
        bool chat_failed = false;
        bool uploaded_only = false;
    };
    void field_start_wifi_scan();
    void field_start_ble_scan();
    void field_start_nmap_scan(const std::string& target);
    void field_start_upload(const std::string& task, const std::string& path, const std::string& name);
    void field_apply_job_result();
    void field_join_job();
    void field_open_tool(const std::string& kind);
    void field_toggle_tool();
    void field_stop_tool();
    void field_poll_tool();
    void field_open_captures();
    void field_refresh_captures();
    void field_open_sync();
    void field_upload_selected();
    void field_record_capture(const std::string& path, const std::string& category, const std::string& kind);
    void field_push_assets();
    void start_voice();
    static std::string voice_temp_path();
    void stop_voice();
    std::string field_tool_body() const;

    viewmodel::AppViewModel& vm_;
    lv_obj_t* root_ = nullptr;
    lv_obj_t* bar_icon_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* status_label_ = nullptr;
    lv_obj_t* content_ = nullptr;
    lv_obj_t* footer_label_ = nullptr;
    lv_obj_t* scroll_box_ = nullptr;
    lv_obj_t* text_label_ = nullptr;

    Page page_ = Page::Connect;
    std::vector<Page> back_stack_;
    std::vector<Row> rows_;
    int selected_ = 0;
    int scroll_top_ = 0;
    int last_revision_ = -1;
    viewmodel::ConnState last_state_ = viewmodel::ConnState::Disconnected;
    uint32_t last_poll_ms_ = 0;

    InputMode input_mode_ = InputMode::None;
    std::string edit_prompt_, edit_buffer_;
    bool edit_masked_ = false;
    int chat_undelivered_seen_ = 0;
    std::function<void(const std::string&)> edit_callback_;
    std::string confirm_message_;
    std::function<void()> confirm_action_;
    bool confirm_turbo_ = false;

    // connection / login
    std::string login_password_;
    std::string note_;
    std::string task_filter_;
    bool suppress_network_ = false;
    std::vector<model::NmapHost> field_nmap_hosts_;
    std::vector<model::WifiObservation> field_wifi_rows_;
    std::vector<model::CaptureFile> field_captures_;
    // new task
    std::string new_goal_ = "Inspect the scoped target and report observed facts";
    std::string new_desc_ = "Created from ARTEX Pocket";
    std::vector<bool> new_profile_selected_;
    model::TaskOptions new_options_;
    // approvals
    std::string pending_id_;
    bool allow_egress_ = false;
    bool intent_cancel_hard_ = false;
    std::string approval_history_json_;
    std::string approval_history_error_;
    std::string approval_rules_json_;
    std::string approval_rules_error_;
    // findings
    std::string finding_id_;
    int task_tab_ = 0;
    int approval_tab_ = 0;
    int traffic_pane_ = 0;
    int finding_severity_ = 0;
    int finding_status_ = 0;
    int finding_verification_ = 0;
    std::string finding_query_;
    bool show_finding_bindings_ = false;
    bool show_finding_lineage_ = false;
    FindingsView findings_view_ = FindingsView::List;
    std::vector<std::pair<std::string, long long>> findings_view_rows_;
    std::string findings_view_error_;
    bool findings_view_loaded_ = false;
    int finding_export_format_ = 0;
    // traffic
    std::string traffic_host_, traffic_method_, traffic_query_;
    // generic text page
    std::string text_title_, text_body_, text_footer_, text_source_;
    // LLM hub: id of the profile row the selection last rested on. The
    // "Reset breaker" row sits below the profile list, so by the time it is
    // entered the selection has already left the profile rows.
    std::string llm_profile_id_;
    // field
    std::string field_kind_;
    std::string field_status_ = "idle";
    std::string field_iface_;
    std::string field_target_;
    std::string field_pcap_path_;
    std::vector<std::string> field_lines_;
    std::vector<int> field_trace_;
    std::vector<std::string> field_capture_paths_;
    int field_capture_selected_ = 0;
    bool field_running_ = false;
    bool field_authorized_ = false;
    std::string field_text_buffer_;
    std::string field_result_note_;
    std::unique_ptr<platform::ProcessHandle> field_proc_;
    std::unique_ptr<platform::ProcessHandle> field_text_proc_;
    std::unique_ptr<platform::ProcessHandle> field_hop_proc_;
    // Background field job (thread + shared state). Only touched on the UI
    // thread except inside the worker lambda.
    std::unique_ptr<FieldJob> job_;
    std::thread job_thread_;
    std::mutex job_mutex_;
    bool job_done_ = false;
    bool voice_recording_ = false;
    std::unique_ptr<platform::ProcessHandle> voice_proc_;
    std::string voice_temp_path_;
};

} // namespace view
