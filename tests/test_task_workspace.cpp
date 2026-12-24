#include "model/task_workspace.h"

#include "test_support.h"

#include <string>

TEST(goal_text_ok_boundary) {
    CHECK_FALSE(model::goal_text_ok(std::string(79, 'a')));
    CHECK(model::goal_text_ok(std::string(80, 'a')));
    CHECK_FALSE(model::goal_text_ok(""));
}

TEST(coverage_waive_body_exact) {
    std::string err;
    std::string body = model::build_coverage_waive_body("http://192.168.4.34:8088/", "auth", "worker",
                                                        "operator waive", &err);
    CHECK_EQ(body,
             "{\"cells\":[{\"surface\":\"http://192.168.4.34:8088/\",\"risk_area\":\"auth\","
             "\"actor\":\"worker\"}],\"reason\":\"operator waive\"}");
    CHECK(err.empty());
}

TEST(coverage_waive_body_empty_reason_errors) {
    std::string err;
    std::string body =
        model::build_coverage_waive_body("http://192.168.4.34:8088/", "auth", "worker", "", &err);
    CHECK_EQ(body, std::string(""));
    CHECK(!err.empty());

    // error == nullptr must not crash and must still return "".
    std::string body2 =
        model::build_coverage_waive_body("http://192.168.4.34:8088/", "auth", "worker", "", nullptr);
    CHECK_EQ(body2, std::string(""));
}

TEST(coverage_waive_body_escapes_quotes) {
    std::string err;
    std::string body =
        model::build_coverage_waive_body("sur\"face", "risk'area", "actor\\name", "reason \"quoted\"", &err);
    CHECK(err.empty());
    CHECK(body.find("\"reason\":\"reason \\\"quoted\\\"\"") != std::string::npos);
    CHECK(body.find("sur\\\"face") != std::string::npos);
}

TEST(intent_control_body_contains_keys) {
    std::string body = model::build_intent_control_body("cancel", "user stop", "hard");
    CHECK(body.find("\"action\":\"cancel\"") != std::string::npos);
    CHECK(body.find("\"reason\":\"user stop\"") != std::string::npos);
    CHECK(body.find("\"mode\":\"hard\"") != std::string::npos);
}

TEST(goal_body_emits_text_and_vulnclass) {
    std::string body = model::build_goal_body("goal text", "auth");
    CHECK(body.find("\"text\":\"goal text\"") != std::string::npos);
    CHECK(body.find("\"vulnclass\":\"auth\"") != std::string::npos);
}

TEST(retarget_body_contains_keys) {
    std::string body = model::build_retarget_body("oldhost.example", "http://new.example");
    CHECK(body.find("\"old_host\":\"oldhost.example\"") != std::string::npos);
    CHECK(body.find("\"new_base_url\":\"http://new.example\"") != std::string::npos);
}