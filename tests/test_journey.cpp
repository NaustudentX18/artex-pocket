#include "test_support.h"

#include "mock_server.h"
#include "model/findings_util.h"
#include "model/task_actions.h"
#include "viewmodel/app_viewmodel.h"

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <unistd.h>

namespace {

bool pump_until(viewmodel::AppViewModel& vm, const std::function<bool()>& predicate, int timeout_ms = 4000) {
    return testnet::wait_until([&] {
        vm.drain();
        return predicate();
    }, timeout_ms);
}

std::string journey_config_path() {
    return (std::filesystem::temp_directory_path() /
            ("artex-pocket-journey-" + std::to_string(::getpid()) + ".conf")).string();
}

} // namespace

TEST(journey_connect_login_tasks_create_decide_report_logout) {
    const std::string config = journey_config_path();
    std::filesystem::remove(config);
    ::unsetenv("ARTEX_POCKET_CONFIG");
    ::unsetenv("ARTEX_POCKET_DATA");

    testnet::MockServer srv;
    viewmodel::AppViewModel vm(config);
    vm.set_server_url(srv.url(""));

    const std::string findings_path = "/api/exploration/findings?" +
        model::build_findings_query("", "", "", "", "", 1, 50);
    srv.expect("POST", "/api/auth/login", 200, R"({"token":"tok-journey"})");
    srv.expect("GET", "/api/health", 200, R"({"ok":true,"version":"0.7.2"})");
    srv.expect("GET", "/api/tasks", 200,
               R"({"tasks":[{"id":"7","name":"Lab","status":"running","turbo":false,"target_gate":true,"goals_total":2,"goals_met":1}],"active":"7"})");
    srv.expect("GET", "/api/intercept/pending", 200,
               R"({"pending":[{"id":"41","task_id":"7","agent_name":"worker-1","tool_name":"bash","tool_input":{"command":"curl http://192.168.4.34:8088/"},"status":"pending","risk":{"score":72,"level":"high","reasons":["target gate"]}}]})");
    srv.expect("GET", findings_path, 200,
               R"({"items":[{"id":"12","name":"Directory listing","severity":"medium","status":"open","verification_status":"verified"}],"total":1,"page":1,"page_size":50})");
    srv.expect("GET", "/api/llm/profiles", 200,
               R"({"profiles":[{"id":"6","name":"mac-cyber-tiel-35b","model":"cyber-tiel-35b","context_window_k":240,"is_default":true}]})");
    srv.expect("GET", "/api/llm/pool", 200, R"({"enabled":false,"chain":[]})");

    vm.login("correct-password");
    CHECK(pump_until(vm, [&] {
        return vm.state() == viewmodel::ConnState::Authenticated && !vm.tasks().empty() &&
               !vm.findings().items.empty() && !vm.profiles().empty();
    }));
    CHECK_EQ(srv.mismatch_count(), 0);
    CHECK_EQ(vm.tasks().size(), 1u);
    CHECK_EQ(vm.tasks()[0].id, std::string("7"));
    CHECK_EQ(vm.pending().size(), 1u);
    CHECK_EQ(vm.findings().items.size(), 1u);
    CHECK_EQ(vm.profiles().size(), 1u);
    CHECK_EQ(vm.settings().token, std::string("tok-journey"));

    bool created = false;
    srv.expect("POST", "/api/tasks", 200, R"({"id":"8"})");
    srv.expect("GET", "/api/tasks", 200, R"({"tasks":[{"id":"7","name":"Lab","status":"running"}],"active":"7"})");
    model::TaskOptions options;
    vm.create_task("Inspect the lab target", "desc", {6}, options, [&](bool ok, const std::string&) { created = ok; });
    CHECK(pump_until(vm, [&] { return created; }));

    bool decided = false;
    srv.expect("POST", "/api/intercept/pending/41/decide", 200, R"({"ok":true})");
    srv.expect("GET", "/api/intercept/pending", 200, R"({"pending":[]})");
    vm.decide_pending("41", "denied", false, [&](bool ok, const std::string&) { decided = ok; });
    CHECK(pump_until(vm, [&] { return decided && vm.pending().empty(); }));

    srv.expect("GET", "/api/report?task=7", 200, "# Report\nBody text");
    vm.fetch_report("7");
    CHECK(pump_until(vm, [&] { return !vm.report_text().empty(); }));
    CHECK(vm.report_text().find("# Report") != std::string::npos);

    srv.expect("POST", "/api/auth/logout", 200, R"({"ok":true})");
    vm.logout();
    CHECK(pump_until(vm, [&] { return vm.state() == viewmodel::ConnState::NeedsLogin; }));
    CHECK(vm.settings().token.empty());
    std::filesystem::remove(config);
}

TEST(journey_401_moves_back_to_login) {
    const std::string config = journey_config_path();
    std::filesystem::remove(config);
    testnet::MockServer srv;
    viewmodel::AppViewModel vm(config);
    vm.set_server_url(srv.url(""));
    srv.expect("POST", "/api/auth/login", 401, R"({"error":"invalid credentials"})");
    vm.login("bad-password");
    CHECK(pump_until(vm, [&] { return vm.state() == viewmodel::ConnState::NeedsLogin && !vm.error_message().empty(); }));
    CHECK(vm.settings().token.empty());
    std::filesystem::remove(config);
}
