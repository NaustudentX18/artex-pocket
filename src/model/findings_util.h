#pragma once

#include <string>

namespace model {

// Builds the query string (without '?') for GET /api/exploration/findings.
// Empty filter values are omitted. Page/limit are emitted when > 0.
std::string build_findings_query(const std::string& severity,
                                 const std::string& status,
                                 const std::string& verification_status,
                                 const std::string& task_id,
                                 const std::string& q,
                                 int page,
                                 int limit);

// Relative export path: /api/exploration/findings/export?format=...&scope=...
std::string build_findings_export_url(const std::string& format, const std::string& scope);

}  // namespace model