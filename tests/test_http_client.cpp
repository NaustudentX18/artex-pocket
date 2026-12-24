// SPDX-License-Identifier: AGPL-3.0-only
#include <chrono>
#include <string>

#include "mock_server.h"
#include "platform/http_client.h"
#include "test_support.h"

using platform::HttpClient;
using platform::HttpRequest;
using platform::HttpResponse;
using testnet::MockServer;

namespace {

struct Captured {
    bool called = false;
    HttpResponse response;
};

} // namespace

TEST(http_post_sends_bearer_and_json) {
    MockServer server;
    server.expect("POST", "/api/login", 200, R"({"ok":true})");

    HttpClient client;
    client.set_token("tok-123");
    Captured captured;
    client.start(HttpRequest{"POST", server.url("/api/login"), R"({"user":"a"})", {}, 15000,
                             1024 * 1024},
                 [&](HttpResponse response) {
                     captured.called = true;
                     captured.response = response;
                 });
    client.wait_idle_for_test();

    CHECK(captured.called);
    CHECK_EQ(captured.response.status, 200L);
    CHECK_EQ(captured.response.body, std::string(R"({"ok":true})"));
    CHECK(captured.response.error.empty());
    CHECK(captured.response.ok());
    CHECK_FALSE(client.busy());

    CHECK_EQ(server.mismatch_count(), 0);
    CHECK_EQ(server.last_method(), std::string("POST"));
    CHECK_EQ(server.last_path(), std::string("/api/login"));
    CHECK_EQ(server.last_body(), std::string(R"({"user":"a"})"));
    CHECK_EQ(server.last_auth_header(), std::string("Bearer tok-123"));
    CHECK_EQ(server.last_header("content-type"), std::string("application/json"));
    CHECK_EQ(server.last_header("accept"), std::string("application/json"));
}

TEST(http_401_reports_auth_expired_and_keeps_body) {
    MockServer server;
    server.expect("GET", "/api/me", 401, R"({"error":"expired"})");

    HttpClient client;
    client.set_token("stale");
    bool expired = false;
    Captured captured;
    client.set_auth_expired_callback([&] { expired = true; });
    client.start(HttpRequest{"GET", server.url("/api/me"), "", {}, 15000, 1024 * 1024},
                 [&](HttpResponse response) {
                     captured.called = true;
                     captured.response = response;
                 });
    client.wait_idle_for_test();

    CHECK(expired);
    CHECK(captured.called);
    CHECK_EQ(captured.response.status, 401L);
    CHECK_EQ(captured.response.body, std::string(R"({"error":"expired"})"));
    CHECK_FALSE(captured.response.ok());
}

TEST(http_non_2xx_preserves_body) {
    MockServer server;
    server.expect("GET", "/api/boom", 500, "boom");

    HttpClient client;
    Captured captured;
    client.start(HttpRequest{"GET", server.url("/api/boom"), "", {}, 15000, 1024 * 1024},
                 [&](HttpResponse response) {
                     captured.called = true;
                     captured.response = response;
                 });
    client.wait_idle_for_test();

    CHECK(captured.called);
    CHECK_EQ(captured.response.status, 500L);
    CHECK_EQ(captured.response.body, std::string("boom"));
    CHECK(captured.response.error.empty());
    CHECK_FALSE(captured.response.ok());
}

TEST(http_timeout_aborts_quickly) {
    MockServer server;
    server.expect("GET", "/slow", 200, "late", 3000);

    HttpClient client;
    Captured captured;
    HttpRequest request;
    request.method = "GET";
    request.url = server.url("/slow");
    request.timeout_ms = 200;

    const auto started = std::chrono::steady_clock::now();
    client.start(request, [&](HttpResponse response) {
        captured.called = true;
        captured.response = response;
    });
    client.wait_idle_for_test();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();

    CHECK(captured.called);
    CHECK_EQ(captured.response.status, 0L);
    CHECK_FALSE(captured.response.error.empty());
    CHECK(elapsed >= 150);
    CHECK(elapsed < 1500);
}

TEST(http_size_cap_reports_error) {
    MockServer server;
    server.expect("GET", "/big", 200, std::string(4096, 'x'));

    HttpClient client;
    Captured captured;
    HttpRequest request;
    request.method = "GET";
    request.url = server.url("/big");
    request.max_bytes = 512;
    client.start(request, [&](HttpResponse response) {
        captured.called = true;
        captured.response = response;
    });
    client.wait_idle_for_test();

    CHECK(captured.called);
    CHECK_EQ(captured.response.error, std::string("response exceeds 512 bytes"));
    CHECK(captured.response.body.empty());
}

TEST(http_cancel_drops_request_and_queue) {
    MockServer server;
    server.expect_hold("GET", "/hang");
    server.expect("GET", "/after", 200, "after");

    HttpClient client;
    bool cancelled_called = false;
    HttpRequest request;
    request.method = "GET";
    request.url = server.url("/hang");
    client.start(request, [&](HttpResponse) { cancelled_called = true; });

    CHECK(testnet::wait_until([&] { return server.request_count() >= 1; }, 2000));
    client.cancel();
    client.wait_idle_for_test();
    CHECK_FALSE(cancelled_called);
    CHECK_FALSE(client.busy());

    Captured captured;
    HttpRequest next;
    next.method = "GET";
    next.url = server.url("/after");
    client.start(next, [&](HttpResponse response) {
        captured.called = true;
        captured.response = response;
    });
    client.wait_idle_for_test();

    CHECK(captured.called);
    CHECK_EQ(captured.response.status, 200L);
    CHECK_EQ(captured.response.body, std::string("after"));
}
