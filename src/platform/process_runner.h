// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>
#include <vector>

namespace platform {

// Result of one blocking run_process() call.
struct ProcessResult {
    int exit_code{-1};
    bool timed_out{false};
    bool started{false};
    std::string output; // merged stdout + stderr
    std::string error;  // why the run failed or timed out; empty otherwise
};

// Runs argv[0] with the remaining entries as arguments and waits for it.
// argv-only: never a shell, so no argument can be interpreted as a command.
// With `as_root` the command runs through `sudo -n --`. A timeout kills the
// child's process group.
ProcessResult run_process(const std::vector<std::string>& argv, int timeout_ms = 30000,
                          bool as_root = false);

// Supervises one long-running child (tcpdump, channel hopper, ...).
// Not thread-safe: one handle belongs to one thread at a time.
class ProcessHandle {
public:
    ProcessHandle() = default;
    ~ProcessHandle();

    ProcessHandle(const ProcessHandle&) = delete;
    ProcessHandle& operator=(const ProcessHandle&) = delete;

    // Forks and execs argv (argv-only, `sudo -n --` prefix when `as_root`).
    // With `capture_output` the child's stdout+stderr go to a pipe that
    // read_available()/output() drain; otherwise they go to /dev/null.
    // stdin is always /dev/null. False when a child is already running, argv
    // is empty or fork failed.
    bool start(const std::vector<std::string>& argv, bool as_root = false, bool capture_output = false);

    // True while the child has not been reaped; reaps it when it has exited.
    bool running();

    // SIGTERM to the child's process group, then SIGKILL after a short grace
    // period; reaps the child and closes the pipe. Safe when idle.
    void stop();

    // Waits up to `timeout_ms` for the child to exit; true when it did.
    bool wait(int timeout_ms = 5000);

    // Output read since the previous call (also appended to output()).
    std::string read_available();

    // Everything captured so far (capped at kMaxOutputBytes; see the .cpp).
    const std::string& output() const { return output_; }

    int pid() const { return pid_; }

    // Exit status once reaped (128 + signal when it was killed); -1 before.
    int exit_code() const { return exit_code_; }

private:
    std::string drain();
    void reap(int status);
    void close_pipe();

    int pid_{-1};
    int read_fd_{-1};
    bool running_{false};
    int exit_code_{-1};
    std::string output_;
    bool output_truncated_{false};
};

} // namespace platform
