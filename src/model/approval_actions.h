#pragma once

#include <string>
#include <vector>

#include "art_dto.h"

namespace model {

// POST /api/intercept/pending/{id}/decide body; decision must be allowed|denied.
std::string build_decide_body(const std::string& decision, bool allow_egress);

// POST /api/intercept/pending/batch-decide body; ids deduped preserving
// first-seen order. Returns "" when there are no valid ids or a bad decision.
std::string build_batch_decide_body(const std::vector<std::string>& ids, const std::string& decision, bool allow_egress);

// Filters pending entries by task id; empty task_id returns all.
std::vector<PendingDto> filter_pending_by_task(const std::vector<PendingDto>& pending, const std::string& task_id);

// Maps a risk score to a badge level: >=80 critical, >=60 high, >=35 medium, else low.
const char* risk_badge_level(int score);

}  // namespace model