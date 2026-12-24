#include "test_support.h"

#include "model/findings_util.h"

TEST(findings_query_omits_empty_filters_and_encodes) {
    const std::string q = model::build_findings_query("high", "open", "", "7", "sql injection", 2, 50);
    CHECK(q.find("severity=high") != std::string::npos);
    CHECK(q.find("status=open") != std::string::npos);
    CHECK(q.find("verification_status=") == std::string::npos);
    CHECK(q.find("task_id=7") != std::string::npos);
    CHECK(q.find("q=sql%20injection") != std::string::npos);
    CHECK(q.find("page=2") != std::string::npos);
    CHECK(q.find("limit=50") != std::string::npos);
}

TEST(findings_query_empty_has_no_leading_question_mark) {
    const std::string q = model::build_findings_query("", "", "", "", "", 0, 0);
    CHECK(q.find('?') == std::string::npos);
    CHECK(q.find('=') == std::string::npos);
}

TEST(findings_export_url_formats) {
    const std::string url = model::build_findings_export_url("csv", "filtered");
    CHECK(url.find("/api/exploration/findings/export") == 0);
    CHECK(url.find("format=csv") != std::string::npos);
    CHECK(url.find("scope=filtered") != std::string::npos);
}
