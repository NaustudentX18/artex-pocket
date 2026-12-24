#include "test_support.h"

#include <cJSON.h>

#include "model/json_util.h"
#include "model/task_actions.h"

TEST(tasks_create_body_is_safe_by_default) {
    auto body = model::build_create_task_body("Inspect lab", "desc", {2, 3}, model::TaskOptions{});
    CHECK_EQ(model::json_bool(body, "turbo"), false);
    CHECK_EQ(model::json_bool(body, "target_gate"), true);
    CHECK_EQ(model::json_bool(body, "llm_rotate"), false);
    CHECK_EQ(model::json_bool(body, "coverage_enabled"), true);
    CHECK_EQ(model::json_bool(body, "seed_first_intent"), false);
    CHECK_EQ(model::json_string(body, "goal"), "Inspect lab");
    CHECK_EQ(model::json_string(body, "description"), "desc");
    CHECK_EQ(model::json_string(body, "name"), "");
    CHECK_EQ(model::json_string(body, "task_mode"), "goal");
    CHECK_EQ(model::json_int(body, "timeout_seconds"), 600);
    CHECK_EQ(model::json_int(body, "plan_heartbeat_seconds"), 0);
    // Profile id array must be present with the given ids.
    cJSON* root = nullptr;
    CHECK(model::json_parse(body, &root));
    cJSON* ids = cJSON_GetObjectItem(root, "llm_profile_ids");
    CHECK(cJSON_IsArray(ids));
    CHECK_EQ(cJSON_GetArraySize(ids), 2);
    CHECK_EQ(cJSON_GetArrayItem(ids, 0)->valueint, 2);
    CHECK_EQ(cJSON_GetArrayItem(ids, 1)->valueint, 3);
    cJSON* source = cJSON_GetObjectItem(root, "source_task_ids");
    CHECK(source && cJSON_IsArray(source) && cJSON_GetArraySize(source) == 0);
    cJSON* companies = cJSON_GetObjectItem(root, "company_ids");
    CHECK(companies && cJSON_IsArray(companies) && cJSON_GetArraySize(companies) == 0);
    cJSON* rules = cJSON_GetObjectItem(root, "intercept_rules");
    CHECK(rules && cJSON_IsArray(rules) && cJSON_GetArraySize(rules) == 0);
    cJSON* creds = cJSON_GetObjectItem(root, "credentials");
    CHECK(creds && cJSON_IsArray(creds) && cJSON_GetArraySize(creds) == 0);
    cJSON_Delete(root);
}

TEST(tasks_create_body_honours_explicit_turbo) {
    model::TaskOptions o;
    o.explicit_turbo = true;
    auto body = model::build_create_task_body("g", "d", {1}, o);
    CHECK_EQ(model::json_bool(body, "turbo"), true);
    CHECK_EQ(model::json_bool(body, "target_gate"), true);
}

TEST(tasks_create_body_honours_explicit_target_gate_false) {
    model::TaskOptions o;
    o.target_gate = false;
    o.coverage_enabled = false;
    o.seed_first_intent = true;
    o.timeout_seconds = 30;
    o.task_mode = "coverage";
    auto body = model::build_create_task_body("g", "d", {}, o);
    CHECK_EQ(model::json_bool(body, "target_gate"), false);
    CHECK_EQ(model::json_bool(body, "coverage_enabled"), false);
    CHECK_EQ(model::json_bool(body, "seed_first_intent"), true);
    CHECK_EQ(model::json_int(body, "timeout_seconds"), 30);
    CHECK_EQ(model::json_string(body, "task_mode"), "coverage");
    CHECK_EQ(model::json_bool(body, "turbo"), false);
}

TEST(tasks_control_and_extend_bodies) {
    CHECK_EQ(model::build_control_body("pause"), R"({"action":"pause"})");
    CHECK_EQ(model::build_control_body("resume"), R"({"action":"resume"})");
    CHECK_EQ(model::build_control_body("resume_planning"), R"({"action":"resume_planning"})");
    CHECK_EQ(model::build_extend_body(90), R"({"seconds":90})");
    CHECK_EQ(model::build_extend_body(0), R"({"seconds":0})");
}

TEST(tasks_llm_chain_body) {
    auto body = model::build_llm_chain_body({2, 3}, -1, false);
    cJSON* root = nullptr;
    CHECK(model::json_parse(body, &root));
    cJSON* ids = cJSON_GetObjectItem(root, "llm_profile_ids");
    CHECK(cJSON_IsArray(ids));
    CHECK_EQ(cJSON_GetArraySize(ids), 2);
    cJSON* active = cJSON_GetObjectItem(root, "active_llm_profile_id");
    CHECK(cJSON_IsNull(active));
    CHECK_EQ(model::json_bool(body, "llm_rotate"), false);
    cJSON_Delete(root);

    auto body2 = model::build_llm_chain_body({5}, 5, true);
    CHECK(model::json_parse(body2, &root));
    cJSON* active2 = cJSON_GetObjectItem(root, "active_llm_profile_id");
    CHECK(active2 && cJSON_IsNumber(active2));
    CHECK_EQ((int)active2->valuedouble, 5);
    CHECK_EQ(model::json_bool(body2, "llm_rotate"), true);
    cJSON_Delete(root);
}

TEST(tasks_delete_body) {
    CHECK_EQ(model::build_delete_task_body(false, false, false, false),
             R"({"delete_assets":false,"delete_traffic":false,"delete_files":false,"delete_findings":false})");
    CHECK_EQ(model::build_delete_task_body(true, false, true, false),
             R"({"delete_assets":true,"delete_traffic":false,"delete_files":true,"delete_findings":false})");
}

TEST(tasks_patch_body) {
    CHECK_EQ(model::build_patch_task_body("target_gate", true), R"({"target_gate":true})");
    CHECK_EQ(model::build_patch_task_body("turbo", false), R"({"turbo":false})");
}