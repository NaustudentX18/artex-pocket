// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace model {

struct SseEvent {
    std::string id;
    std::string data;
};

// Incremental text/event-stream parser. feed() may be called with arbitrary
// chunk boundaries; events are only produced on a blank line.
class SseParser {
public:
    void feed(std::string_view chunk);
    std::vector<SseEvent> take_events();
    bool saw_comment() const { return saw_comment_; }

private:
    void handle_line(std::string_view line);
    void dispatch_event();

    std::string buffer_;
    std::string id_;
    std::string last_id_; // persists across events per the SSE spec
    std::string data_;
    bool have_id_ = false;
    bool have_data_ = false;
    bool saw_comment_ = false;
    std::vector<SseEvent> ready_;
};

} // namespace model
