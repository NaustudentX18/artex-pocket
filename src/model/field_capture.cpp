// SPDX-License-Identifier: AGPL-3.0-only
#include "model/field_capture.h"

#include <cctype>

namespace model {
namespace {

bool is_id_char(unsigned char c) {
    return std::isalnum(c) != 0 || c == '.' || c == '_' || c == '-';
}

std::string sanitize_id_part(const std::string& value) {
    std::string out;
    out.reserve(value.size());
    for (char c : value) {
        out += is_id_char(static_cast<unsigned char>(c)) ? c : '_';
    }
    return out.empty() ? std::string("capture") : out;
}

} // namespace

std::string csv_escape(const std::string& value) {
    bool needs_quotes = false;
    for (char c : value) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r') {
            needs_quotes = true;
            break;
        }
    }
    if (!needs_quotes) {
        return value;
    }
    std::string out;
    out.reserve(value.size() + 2);
    out += '"';
    for (char c : value) {
        if (c == '"') {
            out += '"';
        }
        out += c;
    }
    out += '"';
    return out;
}

std::string make_capture_id(const std::string& category, const std::string& kind, long long now_unix,
                            int pid) {
    return sanitize_id_part(category) + "-" + sanitize_id_part(kind) + "-" + std::to_string(now_unix) +
           "-" + std::to_string(pid);
}

} // namespace model
