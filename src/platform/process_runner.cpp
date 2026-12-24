// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/process_runner.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace platform {
namespace {

constexpr int kStopGraceMs = 300;
constexpr int kPollMs = 5;
// Captured output is bounded so a chatty sniffer or huge scan cannot exhaust
// device RAM. Excess bytes are still drained from the pipe and returned by
// read_available(); only the accumulated copy stops growing.
constexpr std::size_t kMaxOutputBytes = 8 * 1024 * 1024;
constexpr char kOutputTruncated[] = "\n..[output truncated at 8 MiB]\n";

void sleep_ms(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

} // namespace

ProcessHandle::~ProcessHandle() {
    stop();
}

bool ProcessHandle::start(const std::vector<std::string>& argv, bool as_root, bool capture_output) {
    if (running_ || argv.empty() || argv[0].empty()) {
        return false;
    }
    close_pipe();
    output_.clear();
    output_truncated_ = false;
    exit_code_ = -1;

    int fds[2] = {-1, -1};
    if (capture_output && ::pipe2(fds, O_CLOEXEC) != 0) {
        return false;
    }

    std::vector<std::string> full;
    if (as_root) {
        full.push_back("sudo");
        full.push_back("-n");
        full.push_back("--");
    }
    full.insert(full.end(), argv.begin(), argv.end());
    std::vector<char*> cargv;
    cargv.reserve(full.size() + 1);
    for (std::string& arg : full) {
        cargv.push_back(const_cast<char*>(arg.c_str()));
    }
    cargv.push_back(nullptr);

    const pid_t pid = ::fork();
    if (pid < 0) {
        if (capture_output) {
            ::close(fds[0]);
            ::close(fds[1]);
        }
        return false;
    }
    if (pid == 0) {
        ::setpgid(0, 0);
        const int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            if (!capture_output) {
                ::dup2(devnull, STDOUT_FILENO);
                ::dup2(devnull, STDERR_FILENO);
            }
        }
        if (capture_output) {
            // The pipe end may land on fd 0..2; move it up before dup2 so
            // closing it later cannot take stdout with it.
            int out = fds[1];
            if (out <= STDERR_FILENO) {
                const int moved = ::fcntl(out, F_DUPFD, 3);
                if (moved >= 0) {
                    out = moved;
                }
            }
            ::dup2(out, STDOUT_FILENO);
            ::dup2(out, STDERR_FILENO);
        }
        ::execvp(cargv[0], cargv.data());
        const char msg[] = "execvp failed\n";
        const ssize_t ignored = ::write(STDERR_FILENO, msg, sizeof(msg) - 1);
        (void)ignored;
        ::_exit(127);
    }

    ::setpgid(pid, pid); // also set in the child; whichever runs first wins
    if (capture_output) {
        ::close(fds[1]);
        read_fd_ = fds[0];
        const int flags = ::fcntl(read_fd_, F_GETFL, 0);
        if (flags >= 0) {
            ::fcntl(read_fd_, F_SETFL, flags | O_NONBLOCK);
        }
    }
    pid_ = static_cast<int>(pid);
    running_ = true;
    return true;
}

std::string ProcessHandle::drain() {
    if (read_fd_ < 0) {
        return {};
    }
    std::string fresh;
    char buffer[4096];
    while (true) {
        const ssize_t n = ::read(read_fd_, buffer, sizeof(buffer));
        if (n > 0) {
            fresh.append(buffer, static_cast<std::size_t>(n));
            continue;
        }
        if (n == 0) {
            close_pipe(); // child closed its end
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            close_pipe();
        }
        break;
    }
    if (!output_truncated_) {
        const std::size_t room = kMaxOutputBytes - output_.size();
        if (fresh.size() > room) {
            output_.append(fresh, 0, room);
            output_.append(kOutputTruncated);
            output_truncated_ = true;
        } else {
            output_ += fresh;
        }
    }
    return fresh;
}

std::string ProcessHandle::read_available() {
    return drain();
}

void ProcessHandle::reap(int status) {
    if (WIFEXITED(status)) {
        exit_code_ = WEXITSTATUS(status);
    }
    else if (WIFSIGNALED(status)) {
        exit_code_ = 128 + WTERMSIG(status);
    }
    else {
        exit_code_ = -1;
    }
    running_ = false;
    pid_ = -1;  // never signal a pid that has been reaped
}

bool ProcessHandle::running() {
    if (!running_) {
        return false;
    }
    drain();
    int status = 0;
    const pid_t result = ::waitpid(pid_, &status, WNOHANG);
    if (result == pid_) {
        reap(status);
        return false;
    }
    if (result < 0) {
        running_ = false; // already reaped elsewhere
        pid_ = -1;
        return false;
    }
    return true;
}

bool ProcessHandle::wait(int timeout_ms) {
    if (pid_ < 0 || !running_) {
        return true;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (true) {
        drain();
        int status = 0;
        const pid_t result = ::waitpid(pid_, &status, WNOHANG);
        if (result == pid_) {
            reap(status);
            drain();
            return true;
        }
        if (result < 0) {
            running_ = false;
            pid_ = -1;
            return true;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        sleep_ms(kPollMs);
    }
}

void ProcessHandle::stop() {
    if (pid_ >= 0 && running_) {
        const pid_t pgid = pid_;
        ::kill(-pgid, SIGTERM);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kStopGraceMs);
        bool leader_reaped = false;
        while (true) {
            int status = 0;
            const pid_t result = ::waitpid(pgid, &status, WNOHANG);
            if (result == pgid) {
                leader_reaped = true;
                // Leader just exited; its pgid is still valid while any orphan
                // member exists, so sweep the group NOW (immediately after
                // waitpid, before anything can recycle the id) and only then
                // reap, which clears pid_.
                ::kill(-pgid, SIGKILL);
                reap(status);
                break;
            }
            if (result < 0) {
                running_ = false;
                pid_ = -1;
                leader_reaped = true;
                break;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                // Leader still alive: sweep the whole group, then reap it.
                ::kill(-pgid, SIGKILL);
                if (::waitpid(pgid, &status, 0) == pgid) {
                    leader_reaped = true;
                    reap(status);
                }
                else {
                    running_ = false;
                    pid_ = -1;
                }
                break;
            }
            sleep_ms(kPollMs);
        }
        (void)leader_reaped;
    }
    drain();
    close_pipe();
    pid_ = -1;
    running_ = false;
}

void ProcessHandle::close_pipe() {
    if (read_fd_ >= 0) {
        ::close(read_fd_);
        read_fd_ = -1;
    }
}

ProcessResult run_process(const std::vector<std::string>& argv, int timeout_ms, bool as_root) {
    ProcessResult result;
    ProcessHandle handle;
    if (!handle.start(argv, as_root, true)) {
        result.error = argv.empty() ? "empty command" : "cannot start " + argv[0];
        return result;
    }
    result.started = true;
    if (!handle.wait(timeout_ms)) {
        result.timed_out = true;
        handle.stop();
        result.error = "timed out after " + std::to_string(timeout_ms) + " ms";
    }
    result.output = handle.output();
    result.exit_code = handle.exit_code();
    return result;
}

} // namespace platform
