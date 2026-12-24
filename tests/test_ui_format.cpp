// SPDX-License-Identifier: AGPL-3.0-only
#include "test_support.h"

#include "model/ui_format.h"

TEST(format_compact_count_scales) {
    CHECK_EQ(model::format_compact_count(42), std::string("42"));
    CHECK_EQ(model::format_compact_count(18422), std::string("18.4k"));
    CHECK_EQ(model::format_compact_count(1250000), std::string("1.25M"));
}

TEST(sum_token_usage_prefers_daily) {
    const std::string usage =
        R"({"daily":[{"input_tokens":1000,"output_tokens":250}],"by_profile":[{"input_tokens":9,"output_tokens":1}]})";
    CHECK_EQ(model::sum_token_usage(usage), 1250LL);
    CHECK_EQ(model::sum_token_usage(R"({"by_profile":[{"input_tokens":3,"output_tokens":4}]})"), 7LL);
    CHECK_EQ(model::sum_token_usage("not-json"), 0LL);
}
