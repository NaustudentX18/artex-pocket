// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>

namespace model {

// 1250000 -> "1.25M", 18422 -> "18.4k", 42 -> "42".
std::string format_compact_count(long long n);

// Sum input+output tokens across a /api/tokens/usage document. 0 on bad JSON.
long long sum_token_usage(const std::string& json_text);

}  // namespace model
