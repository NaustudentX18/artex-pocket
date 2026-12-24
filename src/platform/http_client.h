// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace platform {

struct HttpRequest {
    std::string method = "GET";
    std::string url;
    std::string body;
    std::vector<std::string> headers; // "Name: value" pairs, sent verbatim
    long timeout_ms = 15000;
    size_t max_bytes = 1024 * 1024;
};

struct HttpResponse {
    long status = 0;
    std::string body;
    std::string error; // transport failure or size-cap violation; empty for plain HTTP replies

    bool ok() const { return status >= 200 && status < 300; }
};

// Single worker thread, FIFO request queue, libcurl easy handles.
// Every callback is delivered through the dispatch function (inline by default),
// so a UI layer can hop back onto its own thread.
class HttpClient {
public:
    HttpClient();
    ~HttpClient();

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    void set_token(std::string token);
    void set_dispatch(std::function<void(std::function<void()>)> dispatch);
    void set_auth_expired_callback(std::function<void()> callback);

    void start(HttpRequest request, std::function<void(HttpResponse)> callback);

    // Aborts the in-flight transfer and drops every queued request; cancelled
    // requests never invoke their callback.
    void cancel();

    bool busy() const;

    // Blocks until the queue is empty and no request is in flight.
    void wait_idle_for_test();

private:
    struct Impl;
    Impl* impl_;
};

} // namespace platform
