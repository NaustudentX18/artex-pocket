// SPDX-License-Identifier: AGPL-3.0-only
#include "mock_server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace testnet {
namespace {

std::string lower(std::string text) {
    for (auto& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string trim(const std::string& text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
}

const char* reason_phrase(long status) {
    switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 404: return "Not Found";
    case 500: return "Internal Server Error";
    default: return "Status";
    }
}

} // namespace

struct MockServer::Impl {
    int listen_fd = -1;
    int port = 0;
    std::atomic<bool> stop{false};
    std::thread accept_thread;

    std::mutex mutex;
    std::deque<MockReply> replies;
    std::vector<std::thread> handlers;
    std::vector<int> active_fds;
    std::map<std::string, std::string> last_headers;
    std::string last_method;
    std::string last_path;
    std::string last_body;
    int request_count = 0;
    int mismatch_count = 0;

    void accept_loop();
    void handle(int fd);
    bool read_request(int fd, std::string& method, std::string& target, std::string& body,
                      std::map<std::string, std::string>& headers);
    void respond(int fd, long status, const std::string& body);
    bool sleep_interruptible(int ms);
    void finish(int fd);
};

bool MockServer::Impl::sleep_interruptible(int ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (stop.load(std::memory_order_relaxed)) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

void MockServer::Impl::finish(int fd) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (size_t i = 0; i < active_fds.size(); ++i) {
            if (active_fds[i] == fd) {
                active_fds.erase(active_fds.begin() + static_cast<long>(i));
                break;
            }
        }
    }
    ::close(fd);
}

bool MockServer::Impl::read_request(int fd, std::string& method, std::string& target,
                                    std::string& body,
                                    std::map<std::string, std::string>& headers) {
    std::string raw;
    size_t header_end = std::string::npos;
    size_t content_length = 0;
    bool continue_sent = false;
    char buffer[4096];

    for (;;) {
        if (header_end == std::string::npos) {
            header_end = raw.find("\r\n\r\n");
            if (header_end != std::string::npos) {
                const std::string block = raw.substr(0, header_end);
                size_t line_start = 0;
                bool first = true;
                while (line_start <= block.size()) {
                    size_t line_end = block.find("\r\n", line_start);
                    if (line_end == std::string::npos) {
                        line_end = block.size();
                    }
                    const std::string line = block.substr(line_start, line_end - line_start);
                    line_start = line_end + 2;
                    if (line.empty()) {
                        continue;
                    }
                    if (first) {
                        first = false;
                        const size_t sp1 = line.find(' ');
                        const size_t sp2 = sp1 == std::string::npos
                                               ? std::string::npos
                                               : line.find(' ', sp1 + 1);
                        if (sp1 == std::string::npos) {
                            return false;
                        }
                        method = line.substr(0, sp1);
                        target = sp2 == std::string::npos ? line.substr(sp1 + 1)
                                                          : line.substr(sp1 + 1, sp2 - sp1 - 1);
                        continue;
                    }
                    const size_t colon = line.find(':');
                    if (colon == std::string::npos) {
                        continue;
                    }
                    const std::string name = lower(trim(line.substr(0, colon)));
                    const std::string value = trim(line.substr(colon + 1));
                    headers[name] = value;
                    if (name == "content-length") {
                        content_length = static_cast<size_t>(std::strtoul(value.c_str(), nullptr, 10));
                    }
                }
                if (!continue_sent && content_length > 0) {
                    const auto it = headers.find("expect");
                    if (it != headers.end() && lower(it->second).find("100-continue") != std::string::npos) {
                        const char cont[] = "HTTP/1.1 100 Continue\r\n\r\n";
                        ::send(fd, cont, sizeof(cont) - 1, MSG_NOSIGNAL);
                    }
                    continue_sent = true;
                }
            }
        }
        if (header_end != std::string::npos &&
            raw.size() >= header_end + 4 + content_length) {
            body = raw.substr(header_end + 4, content_length);
            return true;
        }

        struct pollfd pfd { fd, POLLIN, 0 };
        const int ready = ::poll(&pfd, 1, 100);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (ready == 0) {
            if (stop.load(std::memory_order_relaxed)) {
                return false;
            }
            continue;
        }
        const ssize_t count = ::recv(fd, buffer, sizeof(buffer), 0);
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (count == 0) {
            return false;
        }
        raw.append(buffer, static_cast<size_t>(count));
    }
}

void MockServer::Impl::respond(int fd, long status, const std::string& body) {
    std::string head = "HTTP/1.1 " + std::to_string(status) + " " + reason_phrase(status) +
                       "\r\nContent-Type: application/json\r\nContent-Length: " +
                       std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n";
    head += body;
    size_t offset = 0;
    while (offset < head.size()) {
        const ssize_t sent =
            ::send(fd, head.data() + offset, head.size() - offset, MSG_NOSIGNAL);
        if (sent <= 0) {
            if (sent < 0 && errno == EINTR) {
                continue;
            }
            return;
        }
        offset += static_cast<size_t>(sent);
    }
}

void MockServer::Impl::handle(int fd) {
    std::string method;
    std::string target;
    std::string body;
    std::map<std::string, std::string> headers;
    if (!read_request(fd, method, target, body, headers)) {
        finish(fd);
        return;
    }

    MockReply reply;
    bool have_reply = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        last_method = method;
        last_path = target;
        last_body = body;
        last_headers = headers;
        ++request_count;
        if (!replies.empty()) {
            reply = replies.front();
            replies.pop_front();
            have_reply = true;
        }
    }

    if (!have_reply) {
        respond(fd, 500, "no expectation queued");
        finish(fd);
        return;
    }
    if (reply.method != method || reply.path != target) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            ++mismatch_count;
        }
        respond(fd, 400, "unexpected request: " + method + " " + target);
        finish(fd);
        return;
    }

    if (reply.hold_open) {
        char scratch[512];
        while (!stop.load(std::memory_order_relaxed)) {
            struct pollfd pfd { fd, POLLIN, 0 };
            const int ready = ::poll(&pfd, 1, 100);
            if (ready < 0) {
                if (errno == EINTR) {
                    continue;
                }
                break;
            }
            if (ready == 0) {
                continue;
            }
            const ssize_t count = ::recv(fd, scratch, sizeof(scratch), 0);
            if (count <= 0) {
                break;
            }
        }
        finish(fd);
        return;
    }

    if (reply.delay_ms > 0 && !sleep_interruptible(reply.delay_ms)) {
        finish(fd);
        return;
    }

    if (reply.stream) {
        const char head[] = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                            "Cache-Control: no-cache\r\nConnection: close\r\n\r\n";
        ::send(fd, head, sizeof(head) - 1, MSG_NOSIGNAL);
        const char comment[] = ": ok\n\n";
        ::send(fd, comment, sizeof(comment) - 1, MSG_NOSIGNAL);
        for (const auto& chunk : reply.chunks) {
            if (chunk.second > 0 && !sleep_interruptible(chunk.second)) {
                break;
            }
            size_t offset = 0;
            while (offset < chunk.first.size()) {
                const ssize_t sent = ::send(fd, chunk.first.data() + offset,
                                            chunk.first.size() - offset, MSG_NOSIGNAL);
                if (sent <= 0) {
                    if (sent < 0 && errno == EINTR) {
                        continue;
                    }
                    break;
                }
                offset += static_cast<size_t>(sent);
            }
        }
        finish(fd);
        return;
    }

    respond(fd, reply.status, reply.body);
    finish(fd);
}

void MockServer::Impl::accept_loop() {
    while (!stop.load(std::memory_order_relaxed)) {
        struct pollfd pfd { listen_fd, POLLIN, 0 };
        const int ready = ::poll(&pfd, 1, 100);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (ready == 0) {
            continue;
        }
        const int fd = ::accept(listen_fd, nullptr, nullptr);
        if (fd < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            break;
        }
        std::lock_guard<std::mutex> lock(mutex);
        active_fds.push_back(fd);
        handlers.emplace_back([this, fd] { handle(fd); });
    }
}

MockServer::MockServer() : impl_(new Impl()) {
    impl_->listen_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (impl_->listen_fd < 0) {
        delete impl_;
        impl_ = nullptr;
        return;
    }
    int reuse = 1;
    ::setsockopt(impl_->listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in address {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (::bind(impl_->listen_fd, reinterpret_cast<struct sockaddr*>(&address),
               sizeof(address)) != 0 ||
        ::listen(impl_->listen_fd, 16) != 0) {
        ::close(impl_->listen_fd);
        delete impl_;
        impl_ = nullptr;
        return;
    }
    socklen_t length = sizeof(address);
    if (::getsockname(impl_->listen_fd, reinterpret_cast<struct sockaddr*>(&address), &length) != 0) {
        ::close(impl_->listen_fd);
        delete impl_;
        impl_ = nullptr;
        return;
    }
    impl_->port = ntohs(address.sin_port);
    impl_->accept_thread = std::thread([this] { impl_->accept_loop(); });
}

MockServer::~MockServer() {
    if (impl_ == nullptr) {
        return;
    }
    impl_->stop.store(true, std::memory_order_relaxed);
    close_connections();
    if (impl_->accept_thread.joinable()) {
        impl_->accept_thread.join();
    }
    std::vector<std::thread> handlers;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        handlers.swap(impl_->handlers);
    }
    for (auto& handler : handlers) {
        if (handler.joinable()) {
            handler.join();
        }
    }
    if (impl_->listen_fd >= 0) {
        ::close(impl_->listen_fd);
    }
    delete impl_;
}

void MockServer::expect(std::string method, std::string path, long status, std::string body,
                        int delay_ms) {
    MockReply reply;
    reply.method = std::move(method);
    reply.path = std::move(path);
    reply.status = status;
    reply.body = std::move(body);
    reply.delay_ms = delay_ms;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->replies.push_back(std::move(reply));
}

void MockServer::expect_sse(std::string path, std::vector<std::pair<std::string, int>> chunks) {
    MockReply reply;
    reply.method = "GET";
    reply.path = std::move(path);
    reply.stream = true;
    reply.chunks = std::move(chunks);
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->replies.push_back(std::move(reply));
}

void MockServer::expect_hold(std::string method, std::string path) {
    MockReply reply;
    reply.method = std::move(method);
    reply.path = std::move(path);
    reply.hold_open = true;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->replies.push_back(std::move(reply));
}

std::string MockServer::url(const std::string& path) const {
    return "http://127.0.0.1:" + std::to_string(impl_->port) + path;
}

int MockServer::port() const { return impl_->port; }

std::string MockServer::last_header(const std::string& name) const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const auto it = impl_->last_headers.find(lower(name));
    return it == impl_->last_headers.end() ? std::string() : it->second;
}

std::string MockServer::last_auth_header() const { return last_header("authorization"); }

std::string MockServer::last_method() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->last_method;
}

std::string MockServer::last_path() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->last_path;
}

std::string MockServer::last_body() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->last_body;
}

int MockServer::request_count() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->request_count;
}

int MockServer::mismatch_count() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->mismatch_count;
}

void MockServer::close_connections() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    for (int fd : impl_->active_fds) {
        ::shutdown(fd, SHUT_RDWR);
    }
}

bool wait_until(const std::function<bool()>& predicate, int timeout_ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return predicate();
}

} // namespace testnet
