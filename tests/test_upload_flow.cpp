// SPDX-License-Identifier: AGPL-3.0-only
#include "test_support.h"

#include "cJSON.h"
#include "platform/chunk_upload.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {

constexpr long long kMiB = 1024LL * 1024LL;

struct Recorded {
    std::vector<std::string> requests;
    std::string upload_path;
    bool auth_seen{false};
    bool multipart_field_seen{false};
    bool filename_seen{false};
    bool body_marker_seen{false};
    long long upload_body_bytes{0};
    std::string chat_body;
    int chat_requests{0};
};

class MockUploadServer {
public:
    MockUploadServer(long upload_status, const std::string& filename, long long file_size)
        : upload_status_(upload_status), filename_(filename), file_size_(file_size) {
        listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        int reuse = 1;
        ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        ::bind(listen_fd_, reinterpret_cast<sockaddr*>(&address), sizeof(address));
        ::listen(listen_fd_, 8);
        socklen_t length = sizeof(address);
        ::getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&address), &length);
        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this] { serve(); });
    }

    ~MockUploadServer() {
        stop_.store(true);
        if (thread_.joinable()) {
            thread_.join();
        }
        if (listen_fd_ >= 0) {
            ::close(listen_fd_);
        }
    }

    std::string base_url() const { return "http://127.0.0.1:" + std::to_string(port_); }
    Recorded snapshot() {
        std::lock_guard<std::mutex> lock(mutex_);
        return recorded_;
    }

private:
    void serve() {
        while (!stop_.load()) {
            pollfd descriptor{listen_fd_, POLLIN, 0};
            if (::poll(&descriptor, 1, 50) <= 0) {
                continue;
            }
            const int client = ::accept(listen_fd_, nullptr, nullptr);
            if (client < 0) {
                continue;
            }
            handle(client);
            ::close(client);
        }
    }

    void handle(int fd) {
        std::string data;
        std::size_t header_end = std::string::npos;
        char buffer[65536];
        while (header_end == std::string::npos) {
            const ssize_t got = ::recv(fd, buffer, sizeof(buffer), 0);
            if (got <= 0) return;
            data.append(buffer, static_cast<std::size_t>(got));
            header_end = data.find("\r\n\r\n");
        }
        const std::string head = data.substr(0, header_end);
        std::string body = data.substr(header_end + 4);
        long long content_length = 0;
        const std::size_t length_at = head.find("Content-Length:");
        if (length_at != std::string::npos) {
            content_length = std::atoll(head.c_str() + length_at + 15);
        }
        while (static_cast<long long>(body.size()) < content_length) {
            const ssize_t got = ::recv(fd, buffer, sizeof(buffer), 0);
            if (got <= 0) break;
            body.append(buffer, static_cast<std::size_t>(got));
        }

        std::istringstream line(head.substr(0, head.find("\r\n")));
        std::string method, path;
        line >> method >> path;

        std::lock_guard<std::mutex> lock(mutex_);
        recorded_.requests.push_back(method + " " + path);
        if (head.find("Authorization: Bearer test-token") != std::string::npos) {
            recorded_.auth_seen = true;
        }

        if (method == "POST" && path.rfind("/api/chat/upload", 0) == 0) {
            recorded_.upload_path = path;
            recorded_.upload_body_bytes = static_cast<long long>(body.size());
            recorded_.multipart_field_seen = body.find("name=\"file\"") != std::string::npos;
            recorded_.filename_seen = body.find("filename=\"" + filename_ + "\"") != std::string::npos;
            recorded_.body_marker_seen = body.find("capture-body-marker") != std::string::npos;
            if (upload_status_ != 200) {
                respond(fd, upload_status_, R"({"error":"boom"})");
                return;
            }
            cJSON* attachment = cJSON_CreateObject();
            cJSON_AddStringToObject(attachment, "name", filename_.c_str());
            cJSON_AddStringToObject(attachment, "path", ("uploads/" + filename_).c_str());
            cJSON_AddNumberToObject(attachment, "size", static_cast<double>(file_size_));
            cJSON_AddStringToObject(attachment, "abs", ("/app/data/tasks/4/main/uploads/" + filename_).c_str());
            cJSON* attachments = cJSON_CreateArray();
            cJSON_AddItemToArray(attachments, attachment);
            cJSON* response = cJSON_CreateObject();
            cJSON_AddItemToObject(response, "attachments", attachments);
            char* printed = cJSON_PrintUnformatted(response);
            std::string text = printed ? printed : "";
            if (printed) cJSON_free(printed);
            cJSON_Delete(response);
            respond(fd, 200, text);
            return;
        }
        if (method == "POST" && path.rfind("/api/chat", 0) == 0) {
            recorded_.chat_body = body;
            ++recorded_.chat_requests;
            respond(fd, 200, R"({"status":"accepted","mode":"llm"})");
            return;
        }
        respond(fd, 404, R"({"error":"not found"})");
    }

    static void respond(int fd, long status, const std::string& body) {
        const char* reason = status == 200 ? "OK" : (status == 404 ? "Not Found" : "Internal Server Error");
        std::string response = "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\n";
        response += "Content-Type: application/json\r\n";
        response += "Content-Length: " + std::to_string(body.size()) + "\r\n";
        response += "Connection: close\r\n\r\n";
        response += body;
        std::size_t sent = 0;
        while (sent < response.size()) {
            const ssize_t wrote = ::send(fd, response.data() + sent, response.size() - sent, 0);
            if (wrote <= 0) break;
            sent += static_cast<std::size_t>(wrote);
        }
    }

    int listen_fd_{-1};
    int port_{0};
    long upload_status_{200};
    std::string filename_;
    long long file_size_{0};
    std::atomic<bool> stop_{false};
    std::thread thread_;
    std::mutex mutex_;
    Recorded recorded_;
};

std::string make_temp_capture(long long bytes, const std::string& name) {
    const std::string path = (std::filesystem::temp_directory_path() /
                              ("artex-upload-" + std::to_string(::getpid()) + "-" + name)).string();
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << "capture-body-marker\n";
    std::string block(1024 * 1024, 'A');
    long long remaining = bytes - static_cast<long long>(std::string("capture-body-marker\n").size());
    while (remaining > 0) {
        const long long chunk = std::min<long long>(remaining, static_cast<long long>(block.size()));
        out.write(block.data(), static_cast<std::streamsize>(chunk));
        remaining -= chunk;
    }
    return path;
}

} // namespace

TEST(sha256_matches_published_vectors) {
    CHECK_EQ(platform::sha256_hex(""),
             std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK_EQ(platform::sha256_hex("abc"),
             std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

TEST(upload_flow_multipart_upload_then_chat) {
    const long long size = 10 * kMiB;
    const std::string path = make_temp_capture(size, "cap.csv");
    MockUploadServer server(200, "cap.csv", size);
    std::vector<int> progress;
    platform::UploadCallbacks callbacks;
    callbacks.on_progress = [&](int p) { progress.push_back(p); };
    const platform::UploadResult result = platform::upload_capture_and_chat(
        server.base_url(), "test-token", "4", path, "field_capture", "cap.csv", true, callbacks);
    CHECK(result.ok);
    CHECK_EQ(result.chunks, 1);
    CHECK(!result.attachment_json.empty());
    CHECK_EQ(result.http_status, 200L);
    CHECK(!progress.empty());
    CHECK_EQ(progress.front(), 0);
    CHECK_EQ(progress.back(), 100);
    CHECK(std::is_sorted(progress.begin(), progress.end()));

    const Recorded rec = server.snapshot();
    CHECK(rec.auth_seen);
    CHECK_EQ(rec.requests.size(), 2u);
    CHECK(rec.requests[0].find("/api/chat/upload?scope=task&id=4") != std::string::npos);
    CHECK_EQ(rec.requests[1], std::string("POST /api/chat?task=4"));
    CHECK(rec.multipart_field_seen);
    CHECK(rec.filename_seen);
    CHECK(rec.body_marker_seen);
    CHECK(rec.upload_body_bytes > size);
    CHECK(rec.chat_body.find("\"attachments\"") != std::string::npos);
    CHECK(rec.chat_body.find("uploads/cap.csv") != std::string::npos);
    CHECK(rec.chat_body.find("ARTEX Pocket field capture uploaded") != std::string::npos);
    std::filesystem::remove(path);
}

TEST(upload_flow_stops_on_server_error_and_keeps_item_pending) {
    const std::string path = make_temp_capture(64 * 1024, "err.csv");
    MockUploadServer server(500, "err.csv", 64 * 1024);
    const platform::UploadResult result = platform::upload_capture_and_chat(
        server.base_url(), "test-token", "4", path, "field_capture", "err.csv", true);
    CHECK_FALSE(result.ok);
    CHECK(result.error.find("HTTP 500") != std::string::npos);
    CHECK_EQ(server.snapshot().chat_requests, 0);
    std::filesystem::remove(path);
}

TEST(upload_flow_without_chat_skips_the_chat_request) {
    const std::string path = make_temp_capture(32 * 1024, "nochat.csv");
    MockUploadServer server(200, "nochat.csv", 32 * 1024);
    const platform::UploadResult result = platform::upload_capture_and_chat(
        server.base_url(), "test-token", "4", path, "field_capture", "nochat.csv", false);
    CHECK(result.ok);
    const Recorded rec = server.snapshot();
    CHECK_EQ(rec.requests.size(), 1u);
    CHECK_EQ(rec.chat_requests, 0);
    std::filesystem::remove(path);
}

TEST(upload_flow_rejects_unusable_inputs) {
    const std::string path = make_temp_capture(16, "tiny.csv");
    CHECK_FALSE(platform::upload_capture_and_chat("", "t", "4", path, "k", "tiny.csv").ok);
    CHECK_FALSE(platform::upload_capture_and_chat("http://127.0.0.1:1", "t", "", path, "k", "tiny.csv").ok);
    CHECK_FALSE(platform::upload_capture_and_chat("http://127.0.0.1:1", "t", "4", "", "k", "tiny.csv").ok);
    CHECK_FALSE(platform::upload_capture_and_chat("http://127.0.0.1:1", "t", "4", "/nonexistent/x", "k", "x.csv").ok);
    std::filesystem::remove(path);
}
