#include "cJSON.h"
#include "test_support.h"

#include "model/art_dto.h"
#include "model/json_util.h"

#include <fstream>
#include <sstream>

static std::string read_fixture(const char* name) {
    std::ifstream f(std::string("tests/fixtures/") + name);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

TEST(art_dto_parses_task_list_and_safety_fields) {
    std::string err;
    auto dto = model::parse_task_list(read_fixture("tasks.json"), &err);
    CHECK(dto.has_value());
    CHECK_EQ(dto->tasks.size(), 2u);
    CHECK_EQ(dto->tasks[0].id, "7");
    CHECK_EQ(dto->tasks[0].status, "running");
    CHECK(!(dto->tasks[0].turbo));
    CHECK(dto->tasks[0].target_gate);
    CHECK_EQ(dto->tasks[0].goals_met, 1);
    CHECK_EQ(dto->tasks[0].goals_total, 3);
    CHECK_EQ(dto->tasks[0].llm_profile_ids.size(), 2u);
    CHECK_EQ(dto->tasks[0].llm_profile_ids[0], "2");
    CHECK(dto->tasks[0].coverage_enabled);
    CHECK_EQ(dto->tasks[0].findings_high, 2);
    CHECK_EQ(dto->active, "7");
}

TEST(art_dto_missing_turbo_and_target_gate_default_false) {
    std::string err;
    auto task = model::parse_task(R"({"id":"3","name":"x","status":"queued"})", &err);
    CHECK(task.has_value());
    CHECK(!(task->turbo));
    CHECK(!(task->target_gate));
    CHECK_EQ(task->id, "3");
}

TEST(art_dto_parses_pending_risk_and_tool_input) {
    std::string err;
    auto p = model::parse_pending_list(read_fixture("pending.json"), &err);
    CHECK(p.has_value());
    CHECK_EQ(p->size(), 2u);
    CHECK_EQ((*p)[0].risk.level, "high");
    CHECK((*p)[0].risk.score >= 70);
    CHECK((*p)[0].tool_input_json.find("nmap") != std::string::npos);
    CHECK_EQ((*p)[0].risk.reasons.size(), 2u);
    CHECK_EQ((*p)[0].summary_text(), "nmap -sV 10.0.0.5");
    CHECK_EQ((*p)[1].summary_text(), "https://example.com/admin");
    CHECK_EQ((*p)[0].task_id, "7");
}

TEST(art_dto_pending_summary_truncates_long_tool_input) {
    model::PendingDto pending;
    pending.tool_input_json = std::string(200, 'x');
    CHECK_EQ(pending.summary_text().size(), 80u);  // 79 chars + ellipsis
    pending.tool_input_json = "{}";
    CHECK_EQ(pending.summary_text(), "{}");
}

TEST(art_dto_pending_one_parses) {
    std::string err;
    auto p = model::parse_pending_one(
        R"({"id":42,"task_id":"7","tool_name":"curl","tool_input":{"url":"http://a/b"}})", &err);
    CHECK(p.has_value());
    CHECK_EQ(p->id, "42");
    CHECK_EQ(p->tool_input_json, R"({"url":"http://a/b"})");
}

TEST(art_dto_parses_finding_list_paging_and_bare_array) {
    std::string err;
    auto findings = model::parse_finding_list(read_fixture("findings_list.json"), &err);
    CHECK(findings.has_value());
    CHECK_EQ(findings->size(), 2u);
    CHECK_EQ((*findings)[0].severity, "medium");
    CHECK_EQ((*findings)[0].verification_status, "confirmed");
    CHECK_EQ((*findings)[0].poe_level, "full");
    CHECK((*findings)[0].confidence == 0.85);
    CHECK((*findings)[0].evidence_json.find("screenshot") != std::string::npos);

    auto bare = model::parse_finding_list(R"([{"id":"f-9","severity":"low","status":"open"}])", &err);
    CHECK(bare.has_value());
    CHECK_EQ(bare->size(), 1u);
    CHECK_EQ((*bare)[0].id, "f-9");
}

TEST(art_dto_parses_single_finding) {
    std::string err;
    auto finding = model::parse_finding(read_fixture("finding.json"), &err);
    CHECK(finding.has_value());
    CHECK_EQ(finding->name, "Reflected XSS in search");
    CHECK_EQ(finding->task_id, "7");
    CHECK_EQ(finding->asset, "https://example.com");
}

TEST(art_dto_invalid_json_sets_error) {
    std::string err;
    auto dto = model::parse_task_list("{not json", &err);
    CHECK(!dto.has_value());
    CHECK(!err.empty());
    auto findings = model::parse_finding_list("{\"nope\":1}", &err);
    CHECK(!findings.has_value());
    CHECK(!err.empty());
}

TEST(art_dto_parses_activity_list) {
    std::string err;
    auto list = model::parse_activity_list(read_fixture("activity.json"), &err);
    CHECK(list.has_value());
    CHECK_EQ(list->items.size(), 2u);
    CHECK_EQ(list->items[0].kind, "log");
    CHECK_EQ(list->items[0].session, "main");
    CHECK_EQ(list->items[0].seq, 1);
    CHECK_EQ(list->cursor, "a-2");
}

TEST(art_dto_parses_profiles_with_flags) {
    std::string err;
    auto profiles = model::parse_profiles(read_fixture("profiles.json"), &err);
    CHECK(profiles.has_value());
    CHECK_EQ(profiles->size(), 2u);
    CHECK_EQ((*profiles)[0].id, "2");
    CHECK_EQ((*profiles)[0].name, "primary");
    CHECK((*profiles)[0].is_default);
    CHECK_EQ((*profiles)[0].context_window_k, 128);
    CHECK(!(*profiles)[1].is_default);
    CHECK((*profiles)[1].pool_exclude);

    auto bare = model::parse_profiles(R"([{"id":"5","name":"bare"}])", &err);
    CHECK(bare.has_value());
    CHECK_EQ(bare->size(), 1u);
    CHECK_EQ((*bare)[0].id, "5");
}

TEST(art_dto_parses_health) {
    std::string err;
    auto health = model::parse_health(read_fixture("health.json"), &err);
    CHECK(health.has_value());
    CHECK(health->ok);
    CHECK_EQ(health->service, "artex");
    CHECK_EQ(health->version, "0.7.2");
    CHECK_EQ(health->isolation_mode, "sandbox");
    CHECK_EQ(health->isolation_reason, "network policy");
}

TEST(json_util_helpers_work) {
    CHECK_EQ(model::json_escape("a\"b\\c\nd"), "a\\\"b\\\\c\\nd");
    CHECK_EQ(model::url_encode("a b&c=d/e"), "a%20b%26c%3Dd%2Fe");
    CHECK_EQ(model::url_encode("ABCxyz09-_.~"), "ABCxyz09-_.~");
    CHECK(model::json_bool(R"({"turbo":true})", "turbo"));
    CHECK(!model::json_bool(R"({"turbo":false})", "turbo"));
    CHECK(!model::json_bool(R"({"other":1})", "turbo"));
    CHECK_EQ(model::json_int(R"({"tokens":42})", "tokens"), 42);
    CHECK_EQ(model::json_int(R"({})", "tokens", -1), -1);
    CHECK_EQ(model::json_string(R"({"status":"running"})", "status"), "running");
    CHECK_EQ(model::json_string("garbage", "status", "def"), "def");

    cJSON* root = nullptr;
    CHECK(model::json_parse(R"({"id":7,"s":"str"})", &root));
    CHECK_EQ(model::json_id(cJSON_GetObjectItem(root, "id")), "7");
    CHECK_EQ(model::json_id(cJSON_GetObjectItem(root, "s")), "str");
    CHECK_EQ(model::get_string(root, "missing", "dflt"), "dflt");
    CHECK_EQ(model::get_int64(root, "missing", 9), 9);
    cJSON_Delete(root);

    std::string err;
    CHECK(!model::json_parse("{", nullptr, &err));
    CHECK(!err.empty());
}
TEST(parse_finding_uses_assets_array_when_no_scalar_asset) {
    std::string err;
    const std::string body =
        R"({"id":"f-9","name":"Open redirect","severity":"low","assets":["api.lab.example.com",{"ip":"10.0.0.5"}]})";
    auto f = model::parse_finding(body, &err);
    CHECK(f.has_value());
    if (f) {
        CHECK_EQ(f->asset, std::string("api.lab.example.com, 10.0.0.5"));
    }
    auto legacy = model::parse_finding(R"({"id":"f-1","name":"x","asset":"https://example.com"})", &err);
    CHECK(legacy.has_value());
    if (legacy) {
        CHECK_EQ(legacy->asset, std::string("https://example.com"));
    }
}
