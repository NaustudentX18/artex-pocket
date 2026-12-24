// SPDX-License-Identifier: AGPL-3.0-only
#include <mutex>
#include <string>
#include <vector>

#include "mock_server.h"
#include "model/sse_parser.h"
#include "platform/sse_client.h"
#include "test_support.h"

using model::SseEvent;
using model::SseParser;
using platform::SseClient;
using testnet::MockServer;

namespace {

std::vector<SseEvent> parse_all(const std::string& text) {
    SseParser parser;
    parser.feed(text);
    return parser.take_events();
}

} // namespace

TEST(sse_parser_comment_sets_flag_and_emits_nothing) {
    SseParser parser;
    parser.feed(": keep-alive\n\n");
    CHECK(parser.saw_comment());
    CHECK(parser.take_events().empty());
}

TEST(sse_parser_id_and_data) {
    const auto events = parse_all("id: 7\ndata: hello\n\n");
    CHECK_EQ(events.size(), size_t{1});
    if (events.size() == 1) {
        CHECK_EQ(events[0].id, std::string("7"));
        CHECK_EQ(events[0].data, std::string("hello"));
    }
}

TEST(sse_parser_multiline_data_is_joined) {
    const auto events = parse_all("data: one\ndata: two\ndata: three\n\n");
    CHECK_EQ(events.size(), size_t{1});
    if (events.size() == 1) {
        CHECK_EQ(events[0].data, std::string("one\ntwo\nthree"));
        CHECK(events[0].id.empty());
    }
}

TEST(sse_parser_handles_split_chunks) {
    SseParser parser;
    const std::string stream = "id: 1\ndata: alpha\n\nid: 2\ndata: beta\n\n";
    for (size_t i = 0; i < stream.size(); ++i) {
        parser.feed(std::string_view(stream.data() + i, 1));
    }
    const auto events = parser.take_events();
    CHECK_EQ(events.size(), size_t{2});
    if (events.size() == 2) {
        CHECK_EQ(events[0].id, std::string("1"));
        CHECK_EQ(events[0].data, std::string("alpha"));
        CHECK_EQ(events[1].id, std::string("2"));
        CHECK_EQ(events[1].data, std::string("beta"));
    }
}

TEST(sse_parser_handles_crlf) {
    const auto events = parse_all("id: 3\r\ndata: line\r\n\r\n");
    CHECK_EQ(events.size(), size_t{1});
    if (events.size() == 1) {
        CHECK_EQ(events[0].id, std::string("3"));
        CHECK_EQ(events[0].data, std::string("line"));
    }
}

TEST(sse_parser_keeps_last_event_id_for_idless_events) {
    const auto events = parse_all("id: 5\ndata: a\n\ndata: b\n\n");
    CHECK_EQ(events.size(), size_t{2});
    if (events.size() == 2) {
        CHECK_EQ(events[0].id, std::string("5"));
        CHECK_EQ(events[1].id, std::string("5"));  // inherits the last id
        CHECK_EQ(events[1].data, std::string("b"));
    }
}

TEST(sse_parser_id_only_block_emits_nothing_but_sets_last_id) {
    const auto events = parse_all("id: 9\n\ndata: after\n\n");
    CHECK_EQ(events.size(), size_t{1});
    if (events.size() == 1) {
        CHECK_EQ(events[0].id, std::string("9"));
        CHECK_EQ(events[0].data, std::string("after"));
    }
}

TEST(sse_parser_ignores_unknown_fields_and_empty_blocks) {
    SseParser parser;
    parser.feed("event: message\nretry: 500\n\n");
    CHECK(parser.take_events().empty());
    parser.feed("event: message\ndata: payload\n\n");
    const auto events = parser.take_events();
    CHECK_EQ(events.size(), size_t{1});
    if (events.size() == 1) {
        CHECK_EQ(events[0].data, std::string("payload"));
    }
}

TEST(sse_client_streams_events_and_resumes) {
    MockServer server;
    server.expect_sse("/events?since=0",
                      {{"id: 1\ndata: one\n\n", 0},
                       {"id: 2\ndata: two\n\n", 0},
                       {"id: 3\ndata: three\n\n", 0},
                       {"id: 4\ndata: four\n\n", 50}});

    SseClient client;
    std::mutex mutex;
    std::vector<SseEvent> events;
    bool auth_expired = false;
    client.start(
        server.url("/events"), "tok-abc", 0,
        [&](const SseEvent& event) {
            std::lock_guard<std::mutex> lock(mutex);
            events.push_back(event);
        },
        [](const std::string&) {}, [&] { auth_expired = true; });

    CHECK(testnet::wait_until(
        [&] {
            std::lock_guard<std::mutex> lock(mutex);
            return events.size() >= 4;
        },
        3000));
    const std::string path = server.last_path();
    const std::string auth = server.last_auth_header();
    client.stop();

    std::lock_guard<std::mutex> lock(mutex);
    CHECK_EQ(events.size(), size_t{4});
    CHECK_FALSE(auth_expired);
    CHECK_EQ(path, std::string("/events?since=0"));
    CHECK_EQ(auth, std::string("Bearer tok-abc"));
    if (events.size() == 4) {
        CHECK_EQ(events[0].id, std::string("1"));
        CHECK_EQ(events[0].data, std::string("one"));
        CHECK_EQ(events[3].id, std::string("4"));
        CHECK_EQ(events[3].data, std::string("four"));
    }
    CHECK_FALSE(client.running());
}

TEST(sse_client_reconnect_sends_last_event_id) {
    MockServer server;
    server.expect_sse("/events", {{"id: 1\ndata: one\n\n", 0}});
    server.expect_sse("/events", {{"id: 2\ndata: two\n\n", 0}});

    SseClient client;
    std::mutex mutex;
    std::vector<SseEvent> events;
    client.start(
        server.url("/events"), "tok-abc", -1,
        [&](const SseEvent& event) {
            std::lock_guard<std::mutex> lock(mutex);
            events.push_back(event);
        },
        [](const std::string&) {}, [] {});

    CHECK(testnet::wait_until(
        [&] {
            std::lock_guard<std::mutex> lock(mutex);
            return events.size() >= 2;
        },
        4000));
    const std::string resume = server.last_header("last-event-id");
    const int requests = server.request_count();
    client.stop();

    std::lock_guard<std::mutex> lock(mutex);
    CHECK_EQ(events.size(), size_t{2});
    CHECK(requests >= 2);
    CHECK_EQ(resume, std::string("1"));
    if (events.size() == 2) {
        CHECK_EQ(events[1].id, std::string("2"));
    }
}

TEST(sse_client_401_stops_and_reports_auth_expired) {
    MockServer server;
    server.expect("GET", "/events", 401, R"({"error":"expired"})");

    SseClient client;
    std::mutex mutex;
    bool auth_expired = false;
    bool saw_event = false;
    client.start(
        server.url("/events"), "stale", -1,
        [&](const SseEvent&) {
            std::lock_guard<std::mutex> lock(mutex);
            saw_event = true;
        },
        [](const std::string&) {},
        [&] {
            std::lock_guard<std::mutex> lock(mutex);
            auth_expired = true;
        });

    CHECK(testnet::wait_until(
        [&] {
            std::lock_guard<std::mutex> lock(mutex);
            return auth_expired;
        },
        3000));
    CHECK(testnet::wait_until([&] { return !client.running(); }, 2000));
    client.stop();

    std::lock_guard<std::mutex> lock(mutex);
    CHECK(auth_expired);
    CHECK_FALSE(saw_event);
    CHECK_FALSE(client.running());
}
