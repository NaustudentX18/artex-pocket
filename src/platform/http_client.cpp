// SPDX-License-Identifier: AGPL-3.0-only
#include "http_client.h"

#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>

namespace platform {
namespace {

void ensure_curl_global() {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

struct WriteContext {
    std::string* body;
    size_t max_bytes;
    bool overflow = false;
};

size_t write_callback(char* data, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = static_cast<WriteContext*>(userdata);
    const size_t count = size * nmemb;
    if (ctx->body->size() + count > ctx->max_bytes) {
        ctx->overflow = true;
        return 0; // aborts the transfer
    }
    ctx->body->append(data, count);
    return count;
}

int progress_callback(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto* cancel = static_cast<std::atomic<bool>*>(clientp);
    return cancel->load(std::memory_order_relaxed) ? 1 : 0;
}

bool has_header(const std::vector<std::string>& headers, const char* name) {
    const std::string needle = name;
    for (const auto& header : headers) {
        if (header.size() < needle.size()) {
            continue;
        }
        bool match = true;
        for (size_t i = 0; i < needle.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(header[i])) !=
                std::tolower(static_cast<unsigned char>(needle[i]))) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

HttpResponse perform(const HttpRequest& request, const std::string& token,
                     std::atomic<bool>& cancel) {
    HttpResponse response;
    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        response.error = "curl init failed";
        return response;
    }

    struct curl_slist* headers = nullptr;
    for (const auto& header : request.headers) {
        headers = curl_slist_append(headers, header.c_str());
    }
    if (!has_header(request.headers, "accept")) {
        headers = curl_slist_append(headers, "Accept: application/json");
    }
    if (!token.empty() && !has_header(request.headers, "authorization")) {
        const std::string auth = "Authorization: Bearer " + token;
        headers = curl_slist_append(headers, auth.c_str());
    }
    if (!request.body.empty() && !has_header(request.headers, "content-type")) {
        headers = curl_slist_append(headers, "Content-Type: application/json");
    }

    WriteContext ctx{&response.body, request.max_bytes, false};
    char error_buffer[CURL_ERROR_SIZE] = {0};

    curl_easy_setopt(curl, CURLOPT_URL, request.url.c_str());
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request.method.c_str());
    if (!request.body.empty()) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.data());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
                         static_cast<long>(request.body.size()));
    }
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 5000L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, request.timeout_ms > 0 ? request.timeout_ms : 15000L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error_buffer);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress_callback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &cancel);

    const CURLcode result = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    response.status = status;

    if (ctx.overflow) {
        response.error = "response exceeds " + std::to_string(request.max_bytes) + " bytes";
    } else if (result != CURLE_OK) {
        response.error = error_buffer[0] != '\0' ? error_buffer : curl_easy_strerror(result);
    }

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return response;
}

} // namespace

struct HttpClient::Impl {
    struct Job {
        HttpRequest request;
        std::function<void(HttpResponse)> callback;
    };

    std::mutex mutex;
    std::condition_variable work_cv;
    std::condition_variable idle_cv;
    std::deque<Job> queue;
    bool active = false;
    bool stopping = false;
    std::string token;
    std::function<void(std::function<void()>)> dispatch;
    std::function<void()> auth_expired;
    std::atomic<bool> cancel_flag{false};
    std::thread worker;

    void run();
};

void HttpClient::Impl::run() {
    for (;;) {
        Job job;
        std::string token;
        {
            std::unique_lock<std::mutex> lock(mutex);
            work_cv.wait(lock, [this] { return stopping || !queue.empty(); });
            if (stopping) {
                return;
            }
            job = std::move(queue.front());
            queue.pop_front();
            token = this->token;
            active = true;
            cancel_flag.store(false, std::memory_order_relaxed);
        }

        HttpResponse response = perform(job.request, token, cancel_flag);

        std::function<void(std::function<void()>)> dispatch_copy;
        std::function<void()> auth_copy;
        bool cancelled = false;
        {
            std::lock_guard<std::mutex> lock(mutex);
            cancelled = stopping || cancel_flag.load(std::memory_order_relaxed);
            active = false;
            dispatch_copy = dispatch;
            auth_copy = auth_expired;
        }
        idle_cv.notify_all();
        if (cancelled) {
            continue;
        }

        auto callback = std::move(job.callback);
        dispatch_copy([auth_copy, callback, response]() mutable {
            if (response.status == 401 && auth_copy) {
                auth_copy();
            }
            if (callback) {
                callback(response);
            }
        });
    }
}

HttpClient::HttpClient() : impl_(new Impl()) {
    ensure_curl_global();
    impl_->dispatch = [](std::function<void()> task) { task(); };
    impl_->worker = std::thread([this] { impl_->run(); });
}

HttpClient::~HttpClient() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stopping = true;
        impl_->cancel_flag.store(true, std::memory_order_relaxed);
        impl_->queue.clear();
    }
    impl_->work_cv.notify_all();
    impl_->idle_cv.notify_all();
    if (impl_->worker.joinable()) {
        impl_->worker.join();
    }
    delete impl_;
}

void HttpClient::set_token(std::string token) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->token = std::move(token);
}

void HttpClient::set_dispatch(std::function<void(std::function<void()>)> dispatch) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->dispatch = dispatch ? std::move(dispatch)
                               : std::function<void(std::function<void()>)>(
                                     [](std::function<void()> task) { task(); });
}

void HttpClient::set_auth_expired_callback(std::function<void()> callback) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->auth_expired = std::move(callback);
}

void HttpClient::start(HttpRequest request, std::function<void(HttpResponse)> callback) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->stopping) {
            return;
        }
        impl_->queue.push_back(Impl::Job{std::move(request), std::move(callback)});
    }
    impl_->work_cv.notify_one();
}

void HttpClient::cancel() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->cancel_flag.store(true, std::memory_order_relaxed);
        impl_->queue.clear();
    }
    impl_->idle_cv.notify_all();
}

bool HttpClient::busy() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->active || !impl_->queue.empty();
}

void HttpClient::wait_idle_for_test() {
    std::unique_lock<std::mutex> lock(impl_->mutex);
    impl_->idle_cv.wait(lock, [this] { return !impl_->active && impl_->queue.empty(); });
}

} // namespace platform
