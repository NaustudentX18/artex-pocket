// SPDX-License-Identifier: AGPL-3.0-only
#include "sse_client.h"

#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace platform {
namespace {

constexpr int kBackoffSeconds[] = {1, 2, 4, 8, 16, 30};
constexpr auto kIdleTimeout = std::chrono::seconds(60);

void ensure_curl_global() {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

std::string with_since(const std::string& url, long since) {
    if (since < 0 || url.find("since=") != std::string::npos) {
        return url;
    }
    const char separator = url.find('?') == std::string::npos ? '?' : '&';
    return url + separator + "since=" + std::to_string(since);
}

struct Attempt {
    long status = 0;
    bool received = false;
    std::string error;
};

} // namespace

struct SseClient::Impl {
    std::mutex mutex;
    std::condition_variable cv;
    bool self_owned = false;
    std::atomic<bool> stop_flag{false};
    std::atomic<bool> running{false};
    std::thread worker;

    // Configuration, written by start() while no worker thread exists.
    std::string base_url;
    std::string token;
    long since = -1;
    std::function<void(const model::SseEvent&)> on_event;
    std::function<void(const std::string&)> on_error;
    std::function<void()> on_auth_expired;

    // Worker-thread state.
    CURL* curl = nullptr;
    model::SseParser parser;
    std::string last_event_id;
    std::chrono::steady_clock::time_point last_data{};
    bool idle_timed_out = false;
    bool received_data = false;
    bool stream_ok = false;
    bool status_checked = false;

    void run();
    Attempt connect_once(const std::string& url);

    static size_t write_callback(char* data, size_t size, size_t nmemb, void* userdata);
    static int progress_callback(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t);
};

size_t SseClient::Impl::write_callback(char* data, size_t size, size_t nmemb, void* userdata) {
    auto* self = static_cast<Impl*>(userdata);
    const size_t count = size * nmemb;
    self->last_data = std::chrono::steady_clock::now();
    self->received_data = true;

    if (!self->status_checked) {
        long code = 0;
        curl_easy_getinfo(self->curl, CURLINFO_RESPONSE_CODE, &code);
        self->stream_ok = code == 200;
        self->status_checked = true;
    }

    if (self->stream_ok) {
        self->parser.feed(std::string_view(data, count));
        for (const auto& event : self->parser.take_events()) {
            if (!event.id.empty()) {
                self->last_event_id = event.id;
            }
            if (self->on_event) {
                self->on_event(event);
            }
        }
    }
    return count;
}

int SseClient::Impl::progress_callback(void* clientp, curl_off_t, curl_off_t, curl_off_t,
                                      curl_off_t) {
    auto* self = static_cast<Impl*>(clientp);
    if (self->stop_flag.load(std::memory_order_relaxed)) {
        return 1;
    }
    if (std::chrono::steady_clock::now() - self->last_data > kIdleTimeout) {
        self->idle_timed_out = true;
        return 1;
    }
    return 0;
}

Attempt SseClient::Impl::connect_once(const std::string& url) {
    Attempt attempt;
    curl = curl_easy_init();
    if (curl == nullptr) {
        attempt.error = "curl init failed";
        return attempt;
    }

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Accept: text/event-stream");
    if (!token.empty()) {
        const std::string auth = "Authorization: Bearer " + token;
        headers = curl_slist_append(headers, auth.c_str());
    }
    if (!last_event_id.empty()) {
        const std::string resume = "Last-Event-ID: " + last_event_id;
        headers = curl_slist_append(headers, resume.c_str());
    }

    parser = model::SseParser();
    last_data = std::chrono::steady_clock::now();
    idle_timed_out = false;
    received_data = false;
    stream_ok = false;
    status_checked = false;

    char error_buffer[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 5000L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 0L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, this);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error_buffer);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress_callback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, this);

    const CURLcode result = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &attempt.status);
    attempt.received = received_data;

    if (result != CURLE_OK) {
        if (idle_timed_out) {
            attempt.error = "stream idle for 60s";
        } else if (result == CURLE_ABORTED_BY_CALLBACK) {
            // stop() requested: not an error worth reporting.
        } else {
            attempt.error =
                error_buffer[0] != '\0' ? error_buffer : curl_easy_strerror(result);
        }
    } else if (attempt.status != 0 && attempt.status != 200 && attempt.status != 401) {
        attempt.error = "http status " + std::to_string(attempt.status);
    }

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    curl = nullptr;
    return attempt;
}

void SseClient::Impl::run() {
    running.store(true, std::memory_order_relaxed);
    int attempt_index = 0;
    while (!stop_flag.load(std::memory_order_relaxed)) {
        const std::string url =
            last_event_id.empty() ? with_since(base_url, since) : base_url;
        const Attempt attempt = connect_once(url);
        if (stop_flag.load(std::memory_order_relaxed)) {
            break;
        }
        if (attempt.status == 401) {
            if (on_auth_expired) {
                on_auth_expired();
            }
            break;
        }
        if (attempt.received) {
            attempt_index = 0;
        }
        if (!attempt.error.empty() && on_error) {
            on_error(attempt.error);
        }
        const int delay = kBackoffSeconds[std::min(attempt_index, 5)];
        ++attempt_index;
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait_for(lock, std::chrono::seconds(delay),
                    [this] { return stop_flag.load(std::memory_order_relaxed); });
    }
    running.store(false, std::memory_order_relaxed);
}

SseClient::SseClient() : impl_(new Impl()) { ensure_curl_global(); }

SseClient::~SseClient() {
    stop();
    if (impl_->worker.joinable()) {
        // Only reachable when stop() ran on the SSE thread itself. Detaching
        // then deleting impl_ would leave the running thread with a dangling
        // Impl; leak the Impl on that impossible-in-practice path instead.
        if (impl_->worker.get_id() == std::this_thread::get_id()) {
            impl_->worker.detach();
            impl_->self_owned = true;
            return;
        }
        impl_->worker.join();
    }
    delete impl_;
}

void SseClient::start(const std::string& url, const std::string& token, long since,
                      std::function<void(const model::SseEvent&)> on_event,
                      std::function<void(const std::string&)> on_error,
                      std::function<void()> on_auth_expired) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->worker.joinable()) {
        // A previous worker that exited on its own (e.g. 401) is still
        // joinable; reap it here so the client can be started again. If it is
        // still running, refuse (a worker must not be joined from the caller
        // while active; stop() is the way to end it first).
        if (impl_->running.load(std::memory_order_relaxed)) {
            return;
        }
        if (impl_->worker.get_id() != std::this_thread::get_id()) {
            impl_->worker.join();
        } else {
            return;
        }
    }
    impl_->base_url = url;
    impl_->token = token;
    impl_->since = since;
    impl_->on_event = std::move(on_event);
    impl_->on_error = std::move(on_error);
    impl_->on_auth_expired = std::move(on_auth_expired);
    impl_->last_event_id.clear();
    impl_->stop_flag.store(false, std::memory_order_relaxed);
    impl_->worker = std::thread([this] { impl_->run(); });
}

void SseClient::stop() {
    impl_->stop_flag.store(true, std::memory_order_relaxed);
    impl_->cv.notify_all();
    std::thread worker;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->worker.joinable() &&
            impl_->worker.get_id() != std::this_thread::get_id()) {
            worker.swap(impl_->worker);
        }
    }
    if (worker.joinable()) {
        worker.join();
    }
    impl_->running.store(false, std::memory_order_relaxed);
}

bool SseClient::running() const { return impl_->running.load(std::memory_order_relaxed); }

} // namespace platform
