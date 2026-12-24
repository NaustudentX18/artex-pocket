// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>

namespace model {

// JSON body for POST /api/tasks/<id>/goals.
std::string build_goal_body(const std::string& text, const std::string& vulnclass);

// True when a goal text is long enough for the server contract (min 80 bytes).
bool goal_text_ok(const std::string& text);

// JSON body for intent control (e.g. cancel); mode may be "" to omit nothing
// server-side, but the key is always emitted.
std::string build_intent_control_body(const std::string& action, const std::string& reason,
                                      const std::string& mode);

// JSON body for POST /api/tasks/<id>/coverage/waive.
// Returns the body, or "" when invalid. When reason is empty, sets *error
// (when non-null) and returns "".
std::string build_coverage_waive_body(const std::string& surface, const std::string& risk_area,
                                      const std::string& actor, const std::string& reason,
                                      std::string* error);

// JSON body for POST /api/tasks/<id>/retarget.
std::string build_retarget_body(const std::string& old_host, const std::string& new_base_url);

}  // namespace model