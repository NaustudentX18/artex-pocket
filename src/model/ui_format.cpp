// SPDX-License-Identifier: AGPL-3.0-only
#include "ui_format.h"

#include "cJSON.h"
#include "json_util.h"

#include <cstdio>

namespace model {

std::string format_compact_count(long long n) {
    char buf[32];
    const bool neg = n < 0;
    unsigned long long v = static_cast<unsigned long long>(neg ? -n : n);
    if (v >= 1000000ULL) {
        std::snprintf(buf, sizeof(buf), "%s%.2fM", neg ? "-" : "", static_cast<double>(v) / 1000000.0);
    } else if (v >= 1000ULL) {
        std::snprintf(buf, sizeof(buf), "%s%.1fk", neg ? "-" : "", static_cast<double>(v) / 1000.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%s%llu", neg ? "-" : "", v);
    }
    return buf;
}

long long sum_token_usage(const std::string& json_text) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) return 0;
    long long total = 0;
    auto add_array = [&](const char* key) {
        const cJSON* arr = cJSON_GetObjectItemCaseSensitive(root, key);
        if (!cJSON_IsArray(arr)) return;
        const cJSON* item = nullptr;
        cJSON_ArrayForEach(item, arr) {
            total += get_int64(item, "input_tokens", 0);
            total += get_int64(item, "output_tokens", 0);
        }
    };
    add_array("daily");
    if (total == 0) add_array("by_profile");
    cJSON_Delete(root);
    return total;
}

}  // namespace model
