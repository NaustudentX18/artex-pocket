#pragma once

#include <cstddef>
#include <string>
#include <unordered_set>
#include <vector>

#include "art_dto.h"

namespace model {

// Bounded, deduping store of live activity entries.
class ActivityStore {
public:
    ActivityStore();

    // Parses a single activity event JSON and applies it. Returns false on
    // malformed input (error_count increments); never throws.
    bool apply(const std::string& activity_json, std::string* error = nullptr);

    // Applies a batch of activity entries from a list response.
    void apply_list(const ActivityListDto& list);

    void set_since(const std::string& cursor);
    const std::string& cursor() const;
    const std::vector<ActivityDto>& entries() const;
    size_t size() const;
    void clear();
    int error_count() const;

    static std::string format_row(const ActivityDto& a);
    static const char* kind_name(const std::string& kind);

private:
    std::vector<ActivityDto> entries_;
    std::unordered_set<std::string> seen_;
    std::string cursor_;
    int error_count_ = 0;
};

}  // namespace model