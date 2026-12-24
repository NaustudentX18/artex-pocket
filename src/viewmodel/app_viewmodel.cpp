// SPDX-License-Identifier: AGPL-3.0-only
#include "app_viewmodel.h"

#include "cJSON.h"
#include "model/artex_sync.h"

#include "model/activity_store.h"
#include "model/approval_actions.h"
#include "model/art_dto.h"
#include "model/chat_util.h"
#include "model/findings_util.h"
#include "model/json_util.h"
#include "model/mask.h"
#include "model/task_actions.h"
#include "model/ui_format.h"
#include "platform/backlight.h"
#include "platform/paths.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace viewmodel {
namespace {

constexpr size_t kBodyCap = 32 * 1024;

std::string clip(std::string value, size_t cap = kBodyCap) {
    if (value.size() > cap) {
        value.resize(cap);
        value += "\n..[truncated]";
    }
    return value;
}

std::string pretty_json(const std::string& text, size_t cap = kBodyCap) {
    cJSON* root = nullptr;
    if (model::json_parse(text, &root)) {
        char* printed = cJSON_Print(root);
        cJSON_Delete(root);
        if (printed) {
            std::string out(printed);
            cJSON_free(printed);
            return clip(std::move(out), cap);
        }
    }
    return clip(text, cap);
}

std::string json_id_value(const std::string& id) {
    if (!id.empty()) {
        bool numeric = true;
        for (char c : id) {
            if (c < '0' || c > '9') {
                numeric = false;
                break;
            }
        }
        if (numeric) {
            return id;
        }
    }
    return "\"" + model::json_escape(id) + "\"";
}

std::string extract_error(const std::string& body, const std::string& fallback) {
    std::string err = model::json_string(body, "error");
    if (!err.empty()) {
        return err;
    }
    if (!body.empty()) {
        return clip(body, 300);
    }
    return fallback;
}

void parse_traffic_rows(const std::string& body, std::vector<TrafficRow>& rows, int& next_page,
                        bool& has_next) {
    rows.clear();
    has_next = false;
    cJSON* root = nullptr;
    if (!model::json_parse(body, &root)) {
        return;
    }
    cJSON* array = nullptr;
    if (cJSON_IsArray(root)) {
        array = root;
    } else {
        for (const char* key : {"items", "exchanges", "data", "traffic", "rows"}) {
            cJSON* candidate = cJSON_GetObjectItemCaseSensitive(root, key);
            if (cJSON_IsArray(candidate)) {
                array = candidate;
                break;
            }
        }
    }
    if (array) {
        cJSON* item = nullptr;
        cJSON_ArrayForEach(item, array) {
            if (!cJSON_IsObject(item)) {
                continue;
            }
            TrafficRow row;
            row.id = model::json_id(cJSON_GetObjectItemCaseSensitive(item, "id"));
            row.method = model::get_string(item, "method");
            row.host = model::get_string(item, "host");
            row.path = model::get_string(item, "path");
            row.url = model::get_string(item, "url");
            if (row.url.empty()) {
                std::string scheme = model::get_string(item, "scheme", "http");
                row.url = scheme + "://" + row.host + row.path;
            }
            if (row.host.empty() && row.url.find("://") != std::string::npos) {
                const auto start = row.url.find("://") + 3;
                const auto end = row.url.find('/', start);
                row.host = row.url.substr(start, end == std::string::npos ? std::string::npos : end - start);
                row.path = end == std::string::npos ? std::string("/") : row.url.substr(end);
            }
            long long status = model::get_int64(item, "status", model::get_int64(item, "status_code", 0));
            row.status = status > 0 ? std::to_string(status) : std::string("-");
            row.time = model::get_string(item, "created_at", model::get_string(item, "time", ""));
            if (row.time.empty()) {
                long long ts = model::get_int64(item, "timestamp", model::get_int64(item, "started_unix", 0));
                if (ts > 0) {
                    row.time = std::to_string(ts);
                }
            }
            rows.push_back(row);
        }
    }
    const int total = model::get_int(root, "total", -1);
    const int page = model::get_int(root, "page", -1);
    const int size = model::get_int(root, "size", model::get_int(root, "page_size", 0));
    next_page = page >= 0 ? page + 1 : (next_page + 1);
    has_next = model::get_bool(root, "has_next", false) ||
               (total >= 0 && next_page * std::max(size, 1) < total) ||
               (total < 0 && static_cast<int>(rows.size()) >= 50);
    cJSON_Delete(root);
}

std::string headers_to_text(const cJSON* obj, const char* key) {
    // Header fields arrive either as structured objects/arrays or as a raw
    // header string. Structured values are masked at the JSON key level BEFORE
    // printing: running the line-based masker over pretty-printed JSON would
    // see `"Cookie": "..."` as a name and leak it.
    return model::mask_header_field(cJSON_GetObjectItemCaseSensitive(obj, key));
}

} // namespace

AppViewModel::AppViewModel(std::string settings_path)
    : store_(settings_path.empty() ? platform::config_file_path() : std::move(settings_path)) {
    store_.load(nullptr);
    settings_ = store_.settings();
    if (settings_.server_url.empty()) {
        settings_.server_url = "http://100.105.91.3:8787";
    }
    http_.set_token(settings_.token);
    http_.set_dispatch([this](std::function<void()> fn) {
        enqueue(std::move(fn));
    });
    http_.set_auth_expired_callback([this] {
        enqueue([this] { handle_auth_expired(); });
    });
}

AppViewModel::~AppViewModel() {
    shutting_down_ = true;
    stop_activity_stream();
    http_.cancel();
    // Drain queued callbacks, but request()/enqueue() are inert while
    // shutting_down_ so a callback cannot re-arm HTTP work after cancel().
    drain();
    std::lock_guard<std::mutex> lock(inbox_mutex_);
    while (!inbox_.empty()) {
        inbox_.pop();
    }
}

void AppViewModel::enqueue(std::function<void()> fn) {
    std::lock_guard<std::mutex> lock(inbox_mutex_);
    inbox_.push(std::move(fn));
}

void AppViewModel::drain() {
    for (;;) {
        std::function<void()> fn;
        {
            std::lock_guard<std::mutex> lock(inbox_mutex_);
            if (inbox_.empty()) {
                break;
            }
            fn = std::move(inbox_.front());
            inbox_.pop();
        }
        if (fn) {
            fn();
        }
    }
}

bool AppViewModel::save_settings(std::string* error) {
    settings_.server_url = settings_.server_url.empty() ? "http://100.105.91.3:8787" : settings_.server_url;
    return store_.update([this](model::Settings& target) { target = settings_; }, error);
}

void AppViewModel::set_server_url(const std::string& url) {
    settings_.server_url = url;
    save_settings();
}

void AppViewModel::set_username(const std::string& username) {
    settings_.username = username;
    save_settings();
}

void AppViewModel::set_language(const std::string& lang) {
    settings_.language = lang;
    save_settings();
}

void AppViewModel::set_brightness(int percent) {
    settings_.brightness_percent = std::clamp(percent, 5, 100);
    platform::set_backlight_percent(settings_.brightness_percent);
    save_settings();
}

void AppViewModel::set_state(ConnState state, const std::string& message) {
    state_ = state;
    status_message_ = message;
    touch();
}

void AppViewModel::set_error(const std::string& message) {
    error_message_ = message;
    touch();
}

void AppViewModel::reset_session_state() {
    stop_activity_stream();
    tasks_.clear();
    active_task_ = "";
    pending_.clear();
    findings_ = model::FindingListDto{};
    profiles_.clear();
    profiles_error_.clear();
    pool_text_.clear();
    has_task_detail_ = false;
    task_detail_ = model::TaskDto{};
    task_goals_text_.clear();
    task_intents_text_.clear();
    task_scope_text_.clear();
    task_coverage_text_.clear();
    activity_.clear();
    stream_task_id_.clear();
    stream_cursor_ = 0;
    stream_status_.clear();
    finding_detail_.reset();
    finding_bindings_text_.clear();
    finding_lineage_text_.clear();
    finding_body_text_.clear();
    traffic_.clear();
    traffic_detail_ = TrafficDetail{};
    traffic_page_ = 0;
    traffic_has_next_ = false;
    report_text_.clear();
    report_saved_path_.clear();
    chat_lines_.clear();
    chat_busy_ = false;
    chat_status_note_.clear();
    chat_undelivered_message_.clear();
    chat_undelivered_seq_ = 0;
    health_ = model::HealthDto{};
    command_ = {};
}

void AppViewModel::handle_auth_expired() {
    if (state_ == ConnState::NeedsLogin) {
        return;
    }
    settings_.token.clear();
    // Clear the persisted token too; reloading from the store would resurrect
    // the expired token that request() then re-sends on every call.
    store_.update([](model::Settings& s) { s.token.clear(); }, nullptr);
    http_.set_token("");
    reset_session_state();
    state_ = ConnState::NeedsLogin;
    status_message_ = "Session expired - sign in again";
    touch();
}

void AppViewModel::start() {
    state_ = ConnState::Checking;
    refresh_health();
    if (!settings_.token.empty()) {
        set_state(ConnState::Checking, "Checking session...");
        request("GET", "/api/me", "", [this](const platform::HttpResponse& r) {
            if (r.ok()) {
                set_state(ConnState::Authenticated, "Connected");
                refresh_all();
            } else if (r.status != 401) {
                set_state(ConnState::NeedsLogin, "Not signed in");
            }
        });
    } else {
        set_state(ConnState::NeedsLogin, "Connect to an ARTEX server");
    }
}

void AppViewModel::refresh_health() {
    request("GET", "/api/health", "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            return;
        }
        std::string err;
        auto health = model::parse_health(r.body, &err);
        if (health) {
            health_ = *health;
            touch();
        }
    }, 8000);
}

void AppViewModel::refresh_all() {
    refresh_health();
    refresh_tasks();
    refresh_pending();
    refresh_findings();
    refresh_profiles();
    refresh_pool();
    refresh_command();
}

void AppViewModel::refresh_command() {
    request("GET", "/api/stats", "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) return;
        command_.engine = model::json_string(r.body, "engine_mode", command_.engine);
        command_.traffic_enabled = model::json_bool(r.body, "traffic_enabled", command_.traffic_enabled);
        // /api/stats is the authoritative "loaded" signal for the command bar;
        // the other three calls below only update their own counters.
        command_.loaded = true;
        touch();
    });
    request("GET", "/api/exploration/findings/stats", "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) return;
        command_.findings_open = model::json_int(r.body, "total", 0);
        command_.findings_critical = model::json_int(r.body, "critical", 0);
        command_.findings_high = model::json_int(r.body, "high", 0);
        command_.findings_medium = model::json_int(r.body, "medium", 0);
        command_.findings_low = model::json_int(r.body, "low", 0);
        
        touch();
    });
    request("GET", "/api/tokens/usage", "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) return;
        command_.tokens = model::sum_token_usage(r.body);
        
        touch();
    });
    request("GET", "/api/target-gate/posture", "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) return;
        command_.ungated = static_cast<int>(model::json_int(r.body, "ungated_unfinished_tasks", 0));
        command_.turbo_open = static_cast<int>(model::json_int(r.body, "turbo_unfinished_tasks", 0));
        
        touch();
    });
}

void AppViewModel::login(const std::string& password) {
    error_message_.clear();
    set_state(ConnState::Checking, "Signing in...");
    const std::string body = "{\"username\":\"" + model::json_escape(settings_.username) +
                             "\",\"password\":\"" + model::json_escape(password) + "\"}";
    request("POST", "/api/auth/login", body, [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_state(ConnState::NeedsLogin, "Login failed");
            set_error(extract_error(r.body, r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error));
            return;
        }
        const std::string token = model::json_string(r.body, "token");
        if (token.empty()) {
            set_state(ConnState::NeedsLogin, "Login failed");
            set_error("server did not return a token");
            return;
        }
        settings_.token = token;
        settings_ = settings_;
        std::string save_error;
        store_.update([this](model::Settings& s) {
            s.token = settings_.token;
            s.username = settings_.username;
            s.server_url = settings_.server_url;
        }, &save_error);
        http_.set_token(token);
        error_message_.clear();
        set_state(ConnState::Authenticated, "Connected");
        refresh_all();
    });
}

void AppViewModel::logout() {
    request("POST", "/api/auth/logout", "{}", [this](const platform::HttpResponse&) {
        settings_.token.clear();
        store_.update([this](model::Settings& s) {
            s.token.clear();
        }, nullptr);
        http_.set_token("");
        reset_session_state();
        set_state(ConnState::NeedsLogin, "Signed out");
    });
}

void AppViewModel::request(const std::string& method, const std::string& path, const std::string& body,
                           std::function<void(const platform::HttpResponse&)> cb,
                           long timeout_ms, size_t max_bytes) {
    if (shutting_down_) {
        return;
    }
    std::string base = settings_.server_url;
    while (!base.empty() && base.back() == '/') {
        base.pop_back();
    }
    platform::HttpRequest req;
    req.method = method;
    req.url = (path.rfind("http://", 0) == 0 || path.rfind("https://", 0) == 0) ? path : base + path;
    req.body = body;
    req.timeout_ms = timeout_ms;
    req.max_bytes = max_bytes;
    http_.set_token(settings_.token);
    http_.start(std::move(req), [this, cb](platform::HttpResponse r) {
        if (shutting_down_) {
            return;
        }
        if (r.status == 401 && state_ == ConnState::Authenticated) {
            handle_auth_expired();
        }
        if (cb) {
            cb(r);
        }
        touch();
    });
}

void AppViewModel::refresh_tasks() {
    request("GET", "/api/tasks", "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            return;
        }
        std::string err;
        auto list = model::parse_task_list(r.body, &err);
        if (list) {
            tasks_ = list->tasks;
            active_task_ = list->active;
            touch();
        } else {
            set_error("tasks parse: " + err);
        }
    });
}

void AppViewModel::refresh_pending() {
    request("GET", "/api/intercept/pending", "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            return;
        }
        std::string err;
        auto list = model::parse_pending_list(r.body, &err);
        if (list) {
            pending_ = *list;
            touch();
        } else {
            set_error("pending parse: " + err);
        }
    });
}

void AppViewModel::refresh_findings(const std::string& severity, const std::string& status,
                                    const std::string& verification, const std::string& q, int page) {
    const std::string query = model::build_findings_query(severity, status, verification, "", q, page, 50);
    const std::string path = query.empty() ? std::string("/api/exploration/findings")
                                           : "/api/exploration/findings?" + query;
    request("GET", path, "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "findings request failed"));
            return;
        }
        std::string err;
        auto list = model::parse_finding_list(r.body, &err);
        if (list) {
            findings_.items = *list;
            findings_.total = model::json_int(r.body, "total", static_cast<long long>(list->size()));
            findings_.page = model::json_int(r.body, "page", 1);
            findings_.page_size = model::json_int(r.body, "page_size", findings_.total);
            touch();
        } else {
            set_error("findings parse: " + err);
        }
    });
}

void AppViewModel::refresh_profiles() {
    request("GET", "/api/llm/profiles", "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            profiles_error_ = extract_error(r.body, "profiles request failed");
            touch();
            return;
        }
        std::string err;
        auto list = model::parse_profiles(r.body, &err);
        if (list) {
            profiles_ = *list;
            profiles_error_.clear();
            touch();
        } else {
            profiles_error_ = "profiles parse: " + err;
            touch();
        }
    });
}

void AppViewModel::refresh_pool() {
    request("GET", "/api/llm/pool", "", [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            pool_text_ = pretty_json(r.body);
            touch();
        }
    });
}

void AppViewModel::refresh_task_detail(const std::string& id) {
    request("GET", "/api/tasks/" + model::url_encode(id), "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "task load failed"));
            return;
        }
        std::string err;
        auto task = model::parse_task(r.body, &err);
        if (task) {
            task_detail_ = *task;
            has_task_detail_ = true;
            touch();
        } else {
            set_error("task parse: " + err);
        }
    });
    refresh_task_extras(id);
}

void AppViewModel::refresh_task_extras(const std::string& id) {
    request("GET", "/api/tasks/" + model::url_encode(id) + "/goals", "", [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            task_goals_text_ = pretty_json(r.body);
            touch();
        }
    });
    request("GET", "/api/exploration/intents?task=" + model::url_encode(id), "", [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            task_intents_text_ = pretty_json(r.body);
            touch();
        }
    });
    request("GET", "/api/tasks/" + model::url_encode(id) + "/scope", "", [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            task_scope_text_ = pretty_json(r.body);
            touch();
        }
    });
    request("GET", "/api/tasks/" + model::url_encode(id) + "/coverage", "", [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            task_coverage_text_ = pretty_json(r.body);
            touch();
        }
    });
}

void AppViewModel::refresh_activity_history(const std::string& task_id) {
    // Guarded by the stream generation: a late history reply for a previous
    // task must never clear/repopulate the activity of the task now open.
    const unsigned long generation = stream_generation_;
    request("GET", "/api/exploration/activity?task=" + model::url_encode(task_id) + "&limit=100", "",
            [this, task_id, generation](const platform::HttpResponse& r) {
        if (generation != stream_generation_ || task_id != stream_task_id_) {
            return;
        }
        if (!r.ok()) {
            set_error(extract_error(r.body, "activity load failed"));
            return;
        }
        std::string err;
        auto list = model::parse_activity_list(r.body, &err);
        if (!list) {
            set_error("activity parse: " + err);
            return;
        }
        activity_.clear();
        activity_.apply_list(*list);
        try {
            stream_cursor_ = std::stol(list->cursor);
        } catch (...) {
            stream_cursor_ = 0;
        }
        touch();
    });
}

void AppViewModel::start_activity_stream(const std::string& task_id) {
    stop_activity_stream();
    // New task context: cursor resets and every callback from the old stream
    // (or its history fetch) is ignored by generation.
    ++stream_generation_;
    const unsigned long generation = stream_generation_;
    stream_task_id_ = task_id;
    stream_cursor_ = 0;
    activity_.clear();
    stream_status_ = "connecting";
    stream_active_ = true;
    refresh_activity_history(task_id);
    std::string base = settings_.server_url;
    while (!base.empty() && base.back() == '/') {
        base.pop_back();
    }
    const std::string url = base + "/api/exploration/activity/stream?task=" +
                            model::url_encode(task_id) + "&since=0";
    sse_.start(
        url, settings_.token, 0,
        [this, generation](const model::SseEvent& ev) {
            enqueue([this, ev, generation] {
                if (generation != stream_generation_) {
                    return;
                }
                stream_status_ = "LIVE";
                activity_.apply(ev.data, nullptr);
                try {
                    stream_cursor_ = std::max(stream_cursor_, std::stol(ev.id));
                } catch (...) {
                }
                touch();
            });
        },
        [this, generation](const std::string& err) {
            enqueue([this, err, generation] {
                if (generation != stream_generation_) {
                    return;
                }
                stream_status_ = "reconnecting: " + err;
                touch();
            });
        },
        [this, generation] {
            enqueue([this, generation] {
                if (generation == stream_generation_) {
                    handle_auth_expired();
                }
            });
        });
    touch();
}

void AppViewModel::stop_activity_stream() {
    ++stream_generation_;
    if (stream_active_) {
        sse_.stop();
        stream_active_ = false;
        stream_status_ = "stopped";
        touch();
    }
}

void AppViewModel::refresh_finding_detail(const std::string& id, const std::string& context_task) {
    std::string path = "/api/exploration/findings/" + model::url_encode(id);
    if (!context_task.empty()) {
        path += "?context_task=" + model::url_encode(context_task);
    }
    request("GET", path, "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "finding load failed"));
            return;
        }
        std::string err;
        auto finding = model::parse_finding(r.body, &err);
        if (finding) {
            finding_detail_ = *finding;
            finding_bindings_text_.clear();
            finding_lineage_text_.clear();
            finding_body_text_.clear();
            touch();
        } else {
            set_error("finding parse: " + err);
        }
    });
}

void AppViewModel::refresh_finding_bindings(const std::string& id) {
    request("GET", "/api/exploration/findings/" + model::url_encode(id) + "/traffic", "",
            [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            finding_bindings_text_ = pretty_json(r.body);
            touch();
        } else {
            finding_bindings_text_ = extract_error(r.body, "bindings failed");
            touch();
        }
    });
}

void AppViewModel::refresh_finding_traffic_body(const std::string& finding_id, const std::string& binding_id,
                                               const std::string& side) {
    request("GET", "/api/exploration/findings/" + model::url_encode(finding_id) + "/traffic/" +
                model::url_encode(binding_id) + "/body?side=" + model::url_encode(side) + "&offset=0",
            "", [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            finding_body_text_ = clip(r.body, kBodyCap);
            touch();
        } else {
            finding_body_text_ = extract_error(r.body, "body fetch failed");
            touch();
        }
    });
}

void AppViewModel::refresh_finding_lineage(const std::string& id) {
    request("GET", "/api/exploration/findings/" + model::url_encode(id) + "/lineage", "",
            [this](const platform::HttpResponse& r) {
        finding_lineage_text_ = r.ok() ? pretty_json(r.body) : extract_error(r.body, "lineage failed");
        touch();
    });
}

void AppViewModel::refresh_traffic(const std::string& host, const std::string& method, const std::string& q,
                                   int page) {
    std::string path = "/api/traffic?page=" + std::to_string(page) + "&size=50";
    if (!host.empty()) {
        path += "&host=" + model::url_encode(host);
    }
    if (!method.empty()) {
        path += "&method=" + model::url_encode(method);
    }
    if (!q.empty()) {
        path += "&q=" + model::url_encode(q);
    }
    request("GET", path, "", [this, page](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "traffic request failed"));
            return;
        }
        int next_page = page;
        bool has_next = false;
        parse_traffic_rows(r.body, traffic_, next_page, has_next);
        traffic_page_ = page;
        traffic_has_next_ = has_next;
        touch();
    }, 20000, 2 * 1024 * 1024);
}

void AppViewModel::refresh_traffic_exchange(const std::string& id) {
    request("GET", "/api/traffic/exchange?id=" + model::url_encode(id), "", [this, id](const platform::HttpResponse& r) {
        TrafficDetail detail;
        detail.id = id;
        detail.loaded = true;
        if (!r.ok()) {
            set_error(extract_error(r.body, "exchange load failed"));
            touch();
            return;
        }
        cJSON* root = nullptr;
        if (model::json_parse(r.body, &root)) {
            cJSON* obj = root;
            cJSON* nested = cJSON_GetObjectItemCaseSensitive(root, "exchange");
            if (cJSON_IsObject(nested)) {
                obj = nested;
            }
            detail.id = model::json_id(cJSON_GetObjectItemCaseSensitive(obj, "id"));
            if (detail.id.empty()) {
                detail.id = id;
            }
            detail.method = model::get_string(obj, "method");
            detail.url = model::get_string(obj, "url");
            long long status = model::get_int64(obj, "status", model::get_int64(obj, "status_code", 0));
            detail.status = status > 0 ? std::to_string(status) : std::string("-");
            detail.request_headers = headers_to_text(obj, "requestHeaders");
            if (detail.request_headers.empty()) {
                detail.request_headers = headers_to_text(obj, "request_headers");
            }
            detail.response_headers = headers_to_text(obj, "responseHeaders");
            if (detail.response_headers.empty()) {
                detail.response_headers = headers_to_text(obj, "response_headers");
            }
            detail.request_body = clip(model::get_string(obj, "requestBody", model::get_string(obj, "request_body", "")));
            detail.response_body = clip(model::get_string(obj, "responseBody", model::get_string(obj, "response_body", "")));
            // Live ARTEX returns the raw exchange as req/resp strings, not the
            // structured header fields. Without this the detail screen is blank.
            if (detail.request_body.empty()) {
                detail.request_body = clip(model::get_string(obj, "req"));
            }
            if (detail.response_body.empty()) {
                detail.response_body = clip(model::get_string(obj, "resp"));
            }
            cJSON_Delete(root);
        } else {
            detail.response_body = clip(r.body);
        }
        traffic_detail_ = std::move(detail);
        touch();
    }, 20000, 2 * 1024 * 1024);
}

void AppViewModel::refresh_system() {
    request("GET", "/api/skills", "", [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            system_skills_text_ = pretty_json(r.body);
            touch();
        }
    });
    request("GET", "/api/mcp", "", [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            system_mcp_text_ = pretty_json(r.body);
            touch();
        }
    });
    request("GET", "/api/logs?limit=50", "", [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            system_logs_text_ = pretty_json(r.body);
            touch();
        }
    });
    refresh_health();
    refresh_pool();
}

void AppViewModel::create_task(const std::string& goal, const std::string& description,
                               const std::vector<long long>& profile_ids, const model::TaskOptions& options,
                               std::function<void(bool, const std::string&)> done) {
    const std::string body = model::build_create_task_body(goal, description, profile_ids, options);
    request("POST", "/api/tasks", body, [this, done](const platform::HttpResponse& r) {
        if (!r.ok()) {
            const std::string err = extract_error(r.body, "task creation failed");
            set_error(err);
            if (done) {
                done(false, err);
            }
            return;
        }
        refresh_tasks();
        if (done) {
            done(true, "");
        }
    });
}

void AppViewModel::task_action(const std::string& id, const std::string& action) {
    request("POST", "/api/tasks/" + model::url_encode(id) + "/control", model::build_control_body(action),
            [this, id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "control failed"));
        }
        refresh_task_detail(id);
        refresh_tasks();
    });
}

void AppViewModel::task_extend(const std::string& id, int seconds) {
    request("POST", "/api/tasks/" + model::url_encode(id) + "/extend", model::build_extend_body(seconds),
            [this, id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "extend failed"));
        }
        refresh_task_detail(id);
    });
}

void AppViewModel::task_patch(const std::string& id, const std::string& key, bool value) {
    request("PATCH", "/api/tasks/" + model::url_encode(id), model::build_patch_task_body(key, value),
            [this, id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "update failed"));
        }
        refresh_task_detail(id);
        refresh_tasks();
    });
}

void AppViewModel::task_delete(const std::string& id) {
    request("DELETE", "/api/tasks/" + model::url_encode(id), model::build_delete_task_body(false, false, false, false),
            [this, id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "delete failed"));
            return;
        }
        if (task_detail_.id == id) {
            has_task_detail_ = false;
        }
        refresh_tasks();
    });
}

void AppViewModel::task_set_llm(const std::string& id, const std::vector<long long>& profile_ids, long long active_id) {
    request("PUT", "/api/tasks/" + model::url_encode(id) + "/llm",
            model::build_llm_chain_body(profile_ids, active_id), [this, id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "LLM chain update failed"));
        }
        refresh_task_detail(id);
    });
}

void AppViewModel::decide_pending(const std::string& id, const std::string& decision, bool allow_egress,
                                  std::function<void(bool, const std::string&)> done) {
    request("POST", "/api/intercept/pending/" + model::url_encode(id) + "/decide",
            model::build_decide_body(decision, allow_egress), [this, done](const platform::HttpResponse& r) {
        if (!r.ok()) {
            const std::string err = extract_error(r.body, "decision failed");
            set_error(err);
            if (done) {
                done(false, err);
            }
            return;
        }
        refresh_pending();
        if (done) {
            done(true, r.body);
        }
    });
}

void AppViewModel::batch_decide(const std::vector<std::string>& ids, const std::string& decision, bool allow_egress,
                                std::function<void(bool, const std::string&)> done) {
    const std::string body = model::build_batch_decide_body(ids, decision, allow_egress);
    if (body.empty()) {
        set_error("no valid pending ids");
        if (done) {
            done(false, "no valid pending ids");
        }
        return;
    }
    request("POST", "/api/intercept/pending/batch-decide", body, [this, done](const platform::HttpResponse& r) {
        if (!r.ok()) {
            const std::string err = extract_error(r.body, "batch decision failed");
            set_error(err);
            if (done) {
                done(false, err);
            }
            return;
        }
        refresh_pending();
        if (done) {
            done(true, r.body);
        }
    });
}

void AppViewModel::always_allow(const std::string& id) {
    request("POST", "/api/intercept/pending/" + model::url_encode(id) + "/always-allow", "{}",
            [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "always-allow failed"));
        }
        refresh_pending();
    });
}

void AppViewModel::patch_finding(const std::string& id, const std::string& key, const std::string& value) {
    std::string json_value;
    if (value == "true" || value == "false" || value == "null") {
        json_value = value;
    } else {
        json_value = "\"" + model::json_escape(value) + "\"";
    }
    const std::string body = "{\"" + model::json_escape(key) + "\":" + json_value + "}";
    request("PATCH", "/api/exploration/findings/" + model::url_encode(id), body,
            [this, id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "finding update failed"));
        }
        refresh_finding_detail(id);
        refresh_findings();
    });
}

void AppViewModel::retest_finding(const std::string& id, const std::string& notes) {
    request("POST", "/api/exploration/findings/" + model::url_encode(id) + "/retests",
            "{\"notes\":\"" + model::json_escape(notes) + "\"}", [this, id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "retest failed"));
            return;
        }
        refresh_finding_detail(id);
    });
}

void AppViewModel::deepen_finding(const std::string& id, const std::string& description) {
    request("POST", "/api/exploration/findings/" + model::url_encode(id) + "/deepen",
            "{\"description\":\"" + model::json_escape(description) + "\"}", [this, id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "deepen failed"));
            return;
        }
        refresh_finding_detail(id);
    });
}

void AppViewModel::delete_finding(const std::string& id) {
    request("DELETE", "/api/exploration/findings/" + model::url_encode(id), "", [this, id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "delete failed"));
            return;
        }
        finding_detail_.reset();
        refresh_findings();
    });
}

void AppViewModel::replay_traffic(const std::string& exchange_id) {
    request("POST", "/api/traffic/replay", "{\"id\":" + json_id_value(exchange_id) + "}",
            [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "replay failed"));
        } else {
            status_message_ = "Replay accepted";
            touch();
        }
    }, 30000);
}

void AppViewModel::add_scope(const std::string& task_id, const std::string& kind, const std::string& value) {
    std::string err;
    const std::string body = model::build_scope_body(kind, value, "ARTEX Pocket operator");
    if (body.empty()) {
        set_error(err.empty() ? "invalid scope value" : err);
        return;
    }
    request("POST", "/api/tasks/" + model::url_encode(task_id) + "/scope", body,
            [this, task_id](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "scope add failed"));
        }
        refresh_task_extras(task_id);
    });
}

void AppViewModel::add_chat_line(bool mine, const std::string& text) {
    chat_lines_.push_back({mine, text});
    if (chat_lines_.size() > 100) {
        chat_lines_.erase(chat_lines_.begin());
    }
}

void AppViewModel::refresh_chat_status(const std::string& task_id) {
    request("GET", "/api/tasks/" + model::url_encode(task_id) + "/chat/status", "",
            [this](const platform::HttpResponse& r) {
        if (r.ok()) {
            chat_busy_ = model::json_bool(r.body, "running");
            touch();
        }
    });
}

void AppViewModel::send_chat(const std::string& task_id, const std::string& message) {
    if (message.empty()) {
        return;
    }
    add_chat_line(true, message);
    chat_status_note_ = "";
    touch();
    request("POST", model::build_chat_url(task_id), model::build_chat_body(message),
            [this, task_id, message](const platform::HttpResponse& r) {
        if (r.status == 409) {
            // The agent is busy: nothing was delivered. The generic body error
            // is not used here, and the text is kept so the UI can hand the
            // draft back to the operator instead of losing it.
            chat_status_note_ = "agent busy - message not delivered";
            set_error(chat_status_note_);
            chat_undelivered_message_ = message;
            ++chat_undelivered_seq_;
            touch();
            return;
        }
        if (!r.ok()) {
            chat_status_note_ = extract_error(r.body, "chat send failed");
            set_error(chat_status_note_);
            touch();
            return;
        }
        const std::string mode = model::json_string(r.body, "mode");
        chat_busy_ = (r.status == 202);
        chat_status_note_ = r.status == 202 ? "Sent - " + (mode.empty() ? std::string("llm") : mode) : "Rule reply";
        refresh_chat_status(task_id);
    });
}

void AppViewModel::stop_chat(const std::string& task_id) {
    request("POST", "/api/tasks/" + model::url_encode(task_id) + "/chat/stop", "{}",
            [this](const platform::HttpResponse& r) {
        chat_busy_ = false;
        chat_status_note_ = r.ok() ? "Chat stopped" : extract_error(r.body, "stop failed");
        touch();
    });
}

void AppViewModel::fetch_report(const std::string& task_id) {
    request("GET", model::build_report_url(task_id), "", [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            report_text_ = "Report error: " + extract_error(r.body, "request failed");
            touch();
            return;
        }
        report_text_ = clip(r.body, 2 * 1024 * 1024);
        touch();
    }, 60000, 2 * 1024 * 1024);
}

bool AppViewModel::save_report(const std::string& task_id) {
    if (report_text_.empty()) {
        return false;
    }
    std::string error;
    platform::ensure_directory(platform::exports_dir(), &error);
    const auto now = std::chrono::system_clock::now();
    const auto stamp = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    const std::string path = platform::exports_dir() + "/report-task-" + task_id + "-" + std::to_string(stamp) + ".md";
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        set_error("cannot write report export");
        return false;
    }
    out << report_text_;
    report_saved_path_ = path;
    status_message_ = "Report saved: " + path;
    touch();
    return true;
}

void AppViewModel::set_active_profile(const std::string& id) {
    request("POST", "/api/llm/profiles/active", "{\"id\":" + json_id_value(id) + "}",
            [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "set active failed"));
        }
        refresh_profiles();
        refresh_pool();
    });
}

void AppViewModel::reset_pool(const std::string& id) {
    request("POST", "/api/llm/pool/reset", "{\"id\":" + json_id_value(id) + "}",
            [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            set_error(extract_error(r.body, "pool reset failed"));
        }
        refresh_pool();
        refresh_profiles();
    });
}

void AppViewModel::load_demo(int view_id) {
    (void)view_id;
    state_ = ConnState::Authenticated;
    status_message_ = "Connected (demo)";
    settings_.server_url = "http://100.105.91.3:8787";
    settings_.username = "ARTEX";
    std::string err;

    if (auto h = model::parse_health(
            R"({"ok":true,"service":"artex","version":"0.7.2","isolation":{"mode":"isolated","reason":"docker"}})", &err)) {
        health_ = *h;
    }
    if (auto list = model::parse_task_list(R"({"tasks":[
        {"id":"7","name":"Lab web audit","description":"Internal lab target","goal":"Inspect http://192.168.4.34:8088/","status":"running","goals_total":3,"goals_met":1,"tokens":18422,"turbo":false,"target_gate":true,"paused":false,"active":true,"llm_failover_state":"healthy"},
        {"id":"6","name":"Recon sweep","description":"Passive recon","goal":"Map the lab subnet","status":"paused","goals_total":2,"goals_met":0,"tokens":3201,"turbo":false,"target_gate":true,"paused":true}
      ],"active":"7"})", &err)) {
        tasks_ = list->tasks;
        active_task_ = list->active;
        task_detail_ = list->tasks.front();
        has_task_detail_ = true;
        settings_.last_task = "7";
    }
    if (auto pending = model::parse_pending_list(R"({"pending":[
        {"id":"41","task_id":"7","agent_name":"worker-1","tool_name":"bash","tool_input":{"command":"curl -sS http://192.168.4.34:8088/"},"status":"pending","reason":"Target gate: command dials a scoped host","risk":{"score":72,"level":"high","reasons":["network egress","target gate"]},"created_at":"2026-12-23T14:02:11Z"}
      ]})", &err)) {
        pending_ = *pending;
    }
    {
        const std::string demo = R"({"items":[
        {"id":"12","name":"Directory listing enabled","vulnclass":"misconfig","severity":"medium","status":"open","report_state":"draft","verification_status":"verified","poe_level":"strong","summary":"Web root exposes an index listing.","description":"Autoindex is on for /uploads/.","evidence":["GET /uploads/ -> HTTP 200 listing"],"task_id":"7","asset":"192.168.4.34:8088"}
      ],"total":1,"page":1,"page_size":50})";
        if (auto list = model::parse_finding_list(demo, &err)) {
            findings_.items = *list;
            findings_.total = model::json_int(demo, "total", static_cast<long long>(list->size()));
            findings_.page = model::json_int(demo, "page", 1);
            findings_.page_size = model::json_int(demo, "page_size", 50);
            if (!findings_.items.empty()) {
                finding_detail_ = findings_.items.front();
            }
        }
    }
    if (auto list = model::parse_profiles(R"({"profiles":[
        {"id":"1","name":"mac-cyber-tiel-35b","format":"openai","model":"cyber-tiel-35b","base_url":"http://100.111.188.117:11435/v1","context_window_k":240,"reasoning_effort":"","is_default":true},
        {"id":"2","name":"mac-qwen4-uncensored","format":"openai","model":"qwen4-uncensored","base_url":"http://100.111.188.117:11435/v1","context_window_k":120,"reasoning_effort":"low","is_default":false}
      ]})", &err)) {
        profiles_ = *list;
    }
    pool_text_ = "{\n  \"enabled\": false,\n  \"bind_fallback\": false,\n  \"chain\": [\n    {\"name\":\"mac-cyber-tiel-35b\",\"model\":\"cyber-tiel-35b\",\"is_default\":true}\n  ]\n}";
    task_goals_text_ = "{\"goals\":[{\"id\":\"g1\",\"title\":\"Fetch smoke page\",\"status\":\"met\"},{\"id\":\"g2\",\"title\":\"Enumerate endpoints\",\"status\":\"active\"}]}";
    task_intents_text_ = "{\"intents\":[{\"id\":\"i1\",\"goal\":\"Fetch smoke page\",\"status\":\"done\"}]}";
    task_scope_text_ = "{\"scope\":[{\"id\":\"s1\",\"kind\":\"ip\",\"value\":\"192.168.4.34\"}]}";
    task_coverage_text_ = "{\"percent\":42,\"frontier\":[\"192.168.4.34:8088/uploads/\"]}";
    traffic_ = {
        {"101", "GET", "192.168.4.34:8088", "/", "http://192.168.4.34:8088/", "200", "14:02:01"},
        {"102", "POST", "192.168.4.34:8088", "/login", "http://192.168.4.34:8088/login", "302", "14:02:07"},
    };
    traffic_detail_.id = "101";
    traffic_detail_.method = "GET";
    traffic_detail_.url = "http://192.168.4.34:8088/";
    traffic_detail_.status = "200";
    traffic_detail_.request_headers = "Host: 192.168.4.34:8088\r\nAuthorization: Bearer ***\r\nUser-Agent: artex-worker";
    traffic_detail_.response_headers = "Content-Type: text/html\r\nSet-Cookie: ***";
    traffic_detail_.request_body = "";
    traffic_detail_.response_body = "<html><title>ARTEX smoke</title><body>ok</body></html>";
    traffic_detail_.loaded = true;
    report_text_ = "# ARTEX report - Lab web audit\n\n## Summary\nOne medium finding (directory listing).\n";
    chat_lines_ = {{false, "Task started. Fetching the scoped smoke page."}, {false, "Found directory listing under /uploads/."}};
    system_skills_text_ = "{\"skills\":[{\"name\":\"rea\"},{\"name\":\"web-recon\"}]}";
    system_mcp_text_ = "{\"servers\":[]}";
    system_logs_text_ = "{\"lines\":[\"artex started\",\"worker-1 ready\",\"task 7 running\"]}";
    finding_bindings_text_ = "{\"bindings\":[{\"id\":\"b1\",\"exchange_id\":\"101\",\"quote\":\"Index of /uploads\"}]}";
    activity_.clear();
    activity_.apply(R"({"id":"1","kind":"planner","session":"plan","text":"Planned 2 goals for task 7"})", nullptr);
    activity_.apply(R"({"id":"2","kind":"worker","session":"intent:1","text":"curl -sS http://192.168.4.34:8088/"})", nullptr);
    activity_.apply(R"json({"id":"3","kind":"approval","session":"main","text":"Pending approval: bash curl (risk 72 high)"})json", nullptr);
    stream_status_ = "LIVE";
    command_.engine = "exploring";
    command_.tokens = 21623;
    command_.findings_open = 1;
    command_.findings_critical = 0;
    command_.findings_high = 0;
    command_.findings_medium = 1;
    command_.findings_low = 0;
    command_.ungated = 0;
    command_.turbo_open = 0;
    command_.traffic_enabled = true;
    command_.loaded = true;
    ++revision_;
}

} // namespace viewmodel
