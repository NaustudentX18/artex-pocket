// SPDX-License-Identifier: AGPL-3.0-only
// Loopback-only HTTP/SSE mock server for host tests.
#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace testnet {

struct MockReply {
    std::string method = "GET";
    std::string path = "/";
    long status = 200;
    std::string body;
    int delay_ms = 0;    // delay before the status line is written
    bool stream = false; // text/event-stream: `chunks` are written, then the socket closes
    bool hold_open = false; // accept the request and never answer it
    std::vector<std::pair<std::string, int>> chunks; // (raw bytes, delay before the write)
};

class MockServer {
public:
    MockServer();
    ~MockServer();

    MockServer(const MockServer&) = delete;
    MockServer& operator=(const MockServer&) = delete;

    // Canned replies are consumed in FIFO order, one per request.
    void expect(std::string method, std::string path, long status, std::string body,
                int delay_ms = 0);
    // Streams ": ok" followed by the given chunks (each after its delay in ms),
    // then closes the connection so the client has to reconnect.
    void expect_sse(std::string path, std::vector<std::pair<std::string, int>> chunks);
    void expect_hold(std::string method, std::string path);

    std::string url(const std::string& path) const;
    int port() const;

    std::string last_auth_header() const;
    std::string last_header(const std::string& name) const;
    std::string last_method() const;
    std::string last_path() const;
    std::string last_body() const;
    int request_count() const;
    int mismatch_count() const;

    // Force-close every accepted connection.
    void close_connections();

private:
    struct Impl;
    Impl* impl_;
};

// Bounded polling helper: true once `predicate` holds or the timeout expires.
bool wait_until(const std::function<bool()>& predicate, int timeout_ms);

} // namespace testnet
