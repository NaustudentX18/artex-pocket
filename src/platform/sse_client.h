// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <functional>
#include <string>

#include "sse_parser.h"

namespace platform {

// Long-lived text/event-stream consumer: one dedicated thread owning a libcurl
// easy handle, automatic reconnect with exponential backoff (1,2,4,8,16,30 s),
// resume through Last-Event-ID, and a 60 s idle watchdog.
// All callbacks run on the SSE thread.
class SseClient {
public:
    SseClient();
    ~SseClient();

    SseClient(const SseClient&) = delete;
    SseClient& operator=(const SseClient&) = delete;

    // `since` < 0 means "no since query parameter". Otherwise ?since=<n> is
    // appended (unless the url already carries since=) until an event id is
    // known, after which reconnects resume with Last-Event-ID instead.
    void start(const std::string& url, const std::string& token, long since,
               std::function<void(const model::SseEvent&)> on_event,
               std::function<void(const std::string&)> on_error,
               std::function<void()> on_auth_expired);

    void stop();
    bool running() const;

private:
    struct Impl;
    Impl* impl_;
};

} // namespace platform
