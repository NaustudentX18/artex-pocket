#include "test_support.h"

#include "platform/process_runner.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <signal.h>
#include <string>
#include <thread>
#include <unistd.h>

TEST(process_handle_stop_sweeps_group_after_leader_exits) {
    const std::string pid_file = (std::filesystem::temp_directory_path() /
                                 ("artex-sleep-" + std::to_string(::getpid()) + ".pid")).string();
    std::filesystem::remove(pid_file);
    platform::ProcessHandle handle;
    CHECK(handle.start({"sh", "-c", "sleep 30 & echo $! > " + pid_file}, false, false));
    long long child_pid = 0;
    for (int i = 0; i < 200 && child_pid == 0; ++i) {
        std::ifstream in(pid_file);
        if (in >> child_pid) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(child_pid > 0);
    handle.stop();
    bool alive = true;
    for (int i = 0; i < 100; ++i) {
        if (::kill(static_cast<pid_t>(child_pid), 0) != 0) {
            alive = false;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK_FALSE(alive);
    std::filesystem::remove(pid_file);
}

TEST(run_process_reports_exit_code_output_and_timeout) {
    const platform::ProcessResult ok = platform::run_process({"sh", "-c", "echo hello; exit 3"}, 2000, false);
    CHECK(ok.started);
    CHECK_EQ(ok.exit_code, 3);
    CHECK(ok.output.find("hello") != std::string::npos);
    const platform::ProcessResult slow = platform::run_process({"sleep", "5"}, 150, false);
    CHECK(slow.started);
    CHECK(slow.timed_out);
    CHECK_FALSE(slow.error.empty());
}

TEST(process_handle_stop_twice_is_safe_after_reap) {
    platform::ProcessHandle handle;
    CHECK(handle.start({"sh", "-c", "echo hi; exit 0"}, false, true));
    CHECK(handle.wait(3000));
    CHECK_EQ(handle.exit_code(), 0);
    CHECK_EQ(handle.pid(), -1);
    // Second stop must not signal anything (pid already cleared).
    handle.stop();
    handle.stop();
    CHECK(handle.output().find("hi") != std::string::npos);
}
