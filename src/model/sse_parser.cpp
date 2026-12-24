// SPDX-License-Identifier: AGPL-3.0-only
#include "sse_parser.h"

#include <utility>

namespace model {

void SseParser::feed(std::string_view chunk) {
    buffer_.append(chunk.data(), chunk.size());
    size_t start = 0;
    for (;;) {
        const size_t newline = buffer_.find('\n', start);
        if (newline == std::string::npos) {
            break;
        }
        std::string_view line(buffer_.data() + start, newline - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        handle_line(line);
        start = newline + 1;
    }
    buffer_.erase(0, start);
}

void SseParser::handle_line(std::string_view line) {
    if (line.empty()) {
        dispatch_event();
        return;
    }
    if (line.front() == ':') {
        saw_comment_ = true;
        return;
    }

    std::string_view field = line;
    std::string_view value;
    const size_t colon = line.find(':');
    if (colon == std::string_view::npos) {
        field = line;
    } else {
        field = line.substr(0, colon);
        value = line.substr(colon + 1);
        if (!value.empty() && value.front() == ' ') {
            value.remove_prefix(1);
        }
    }

    if (field == "id") {
        id_.assign(value.data(), value.size());
        have_id_ = true;
        last_id_ = id_;
    } else if (field == "data") {
        if (have_data_) {
            data_.push_back('\n');
        }
        data_.append(value.data(), value.size());
        have_data_ = true;
    }
    // event:/retry:/unknown fields are ignored.
}

void SseParser::dispatch_event() {
    // Only blocks with data are events; a bare `id:` line just updates the
    // persistent Last-Event-ID. Events that omit `id:` inherit the last one.
    if (have_data_) {
        ready_.push_back(SseEvent{have_id_ ? id_ : last_id_, data_});
    }
    id_.clear();
    data_.clear();
    have_id_ = false;
    have_data_ = false;
}

std::vector<SseEvent> SseParser::take_events() {
    std::vector<SseEvent> events;
    events.swap(ready_);
    return events;
}

} // namespace model
