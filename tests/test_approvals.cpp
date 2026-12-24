#include "test_support.h"

#include "model/approval_actions.h"

TEST(approval_decide_body_allows_and_denies) {
    CHECK_EQ(model::build_decide_body("allowed", false), std::string("{\"decision\":\"allowed\",\"allow_egress\":false}"));
    CHECK_EQ(model::build_decide_body("denied", false), std::string("{\"decision\":\"denied\",\"allow_egress\":false}"));
    CHECK_EQ(model::build_decide_body("allowed", true), std::string("{\"decision\":\"allowed\",\"allow_egress\":true}"));
    CHECK_EQ(model::build_decide_body("bogus", false), std::string(""));
}

TEST(approval_batch_body_dedups_ids_and_rejects_empty) {
    const std::string body = model::build_batch_decide_body({"2", "1", "2", " 3 "}, "denied", false);
    CHECK(body.find("[2,1,3]") != std::string::npos);
    CHECK(body.find("\"decision\":\"denied\"") != std::string::npos);
    CHECK(body.find("\"allow_egress\":false") != std::string::npos);
    const std::string allow = model::build_batch_decide_body({"4"}, "allowed", true);
    CHECK(allow.find("\"allow_egress\":true") != std::string::npos);
    CHECK_EQ(model::build_batch_decide_body({}, "denied", false), std::string(""));
    CHECK_EQ(model::build_batch_decide_body({"1"}, "nope", false), std::string(""));
}

TEST(approval_filter_pending_by_task) {
    model::PendingDto a;
    a.id = "1";
    a.task_id = "7";
    model::PendingDto b;
    b.id = "2";
    b.task_id = "8";
    const std::vector<model::PendingDto> all = {a, b};
    CHECK_EQ(model::filter_pending_by_task(all, "7").size(), 1u);
    CHECK_EQ(model::filter_pending_by_task(all, "").size(), 2u);
    CHECK_EQ(model::filter_pending_by_task(all, "9").size(), 0u);
}

TEST(approval_risk_badge_thresholds) {
    CHECK_EQ(std::string(model::risk_badge_level(90)), std::string("critical"));
    CHECK_EQ(std::string(model::risk_badge_level(80)), std::string("critical"));
    CHECK_EQ(std::string(model::risk_badge_level(65)), std::string("high"));
    CHECK_EQ(std::string(model::risk_badge_level(40)), std::string("medium"));
    CHECK_EQ(std::string(model::risk_badge_level(5)), std::string("low"));
}
