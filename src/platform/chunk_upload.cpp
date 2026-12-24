// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/chunk_upload.h"

#include "cJSON.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include <curl/curl.h>

namespace platform {
namespace {

// ---------------------------------------------------------------- SHA-256 --

class Sha256 {
public:
    Sha256() {
        state_[0] = 0x6a09e667u;
        state_[1] = 0xbb67ae85u;
        state_[2] = 0x3c6ef372u;
        state_[3] = 0xa54ff53au;
        state_[4] = 0x510e527fu;
        state_[5] = 0x9b05688cu;
        state_[6] = 0x1f83d9abu;
        state_[7] = 0x5be0cd19u;
    }

    void update(const unsigned char* data, std::size_t size) {
        bit_len_ += static_cast<std::uint64_t>(size) * 8u;
        std::size_t index = 0;
        if (buffer_len_ > 0) {
            while (index < size && buffer_len_ < 64) {
                buffer_[buffer_len_++] = data[index++];
            }
            if (buffer_len_ == 64) {
                transform(buffer_);
                buffer_len_ = 0;
            }
        }
        while (index + 64 <= size) {
            transform(data + index);
            index += 64;
        }
        while (index < size) {
            buffer_[buffer_len_++] = data[index++];
        }
    }

    std::string final_hex() {
        const std::uint64_t total_bits = bit_len_;
        std::size_t index = buffer_len_;
        buffer_[index++] = 0x80u;
        if (index > 56) {
            while (index < 64) {
                buffer_[index++] = 0;
            }
            transform(buffer_);
            index = 0;
        }
        while (index < 56) {
            buffer_[index++] = 0;
        }
        for (int shift = 56; shift >= 0; shift -= 8) {
            buffer_[index++] = static_cast<unsigned char>((total_bits >> shift) & 0xffu);
        }
        transform(buffer_);

        static const char* const kHex = "0123456789abcdef";
        std::string out;
        out.reserve(64);
        for (std::uint32_t word : state_) {
            for (int shift = 28; shift >= 0; shift -= 4) {
                out += kHex[(word >> shift) & 0xfu];
            }
        }
        return out;
    }

private:
    static std::uint32_t rotr(std::uint32_t value, int bits) {
        return (value >> bits) | (value << (32 - bits));
    }

    void transform(const unsigned char* block) {
        static const std::uint32_t k[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
            0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
            0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
            0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
            0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
            0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
            0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
            0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
            0xc67178f2u};

        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
                   (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<std::uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        std::uint32_t a = state_[0];
        std::uint32_t b = state_[1];
        std::uint32_t c = state_[2];
        std::uint32_t d = state_[3];
        std::uint32_t e = state_[4];
        std::uint32_t f = state_[5];
        std::uint32_t g = state_[6];
        std::uint32_t h = state_[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const std::uint32_t ch = (e & f) ^ (~e & g);
            const std::uint32_t temp1 = h + s1 + ch + k[i] + w[i];
            const std::uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = s0 + maj;
            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    std::uint32_t state_[8]{};
    std::uint64_t bit_len_{0};
    unsigned char buffer_[64]{};
    std::size_t buffer_len_{0};
};

// -------------------------------------------------------------------- HTTP --

struct HttpResponse {
    long status{0};
    std::string body;
    std::string error; // transport failure; empty when a response arrived
};

struct CurlGlobal {
    CurlGlobal() { curl_global_init(CURL_GLOBAL_DEFAULT); }
    ~CurlGlobal() { curl_global_cleanup(); }
};

void ensure_curl() {
    static const CurlGlobal instance;
    (void)instance;
}

// JSON replies from the ARTEX server are small; cap the body so a hostile or
// broken peer cannot grow RAM unboundedly. Aborts the transfer on overflow.
constexpr std::size_t kMaxResponseBytes = 4 * 1024 * 1024;

struct BodyContext {
    std::string* body;
    bool overflow = false;
};

std::size_t write_callback(char* data, std::size_t size, std::size_t count, void* user) {
    auto* ctx = static_cast<BodyContext*>(user);
    const std::size_t bytes = size * count;
    if (ctx->body->size() + bytes > kMaxResponseBytes) {
        ctx->overflow = true;
        return 0;
    }
    ctx->body->append(data, bytes);
    return bytes;
}

HttpResponse http_send(const std::string& url, const std::string& token, const char* method,
                       const std::string& content_type, const char* body, std::size_t body_size) {
    HttpResponse response;
    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        response.error = "cannot initialize curl";
        return response;
    }

    struct curl_slist* headers = nullptr;
    if (!token.empty()) {
        headers = curl_slist_append(headers, ("Authorization: Bearer " + token).c_str());
    }
    headers = curl_slist_append(headers, ("Content-Type: " + content_type).c_str());
    headers = curl_slist_append(headers, "Expect:"); // no 100-continue round trip

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body != nullptr ? body : "");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(body_size));
    BodyContext ctx{&response.body, false};
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 600L);

    const CURLcode code = curl_easy_perform(curl);
    if (ctx.overflow) {
        response.error = "response exceeds 4 MiB";
    }
    else if (code != CURLE_OK) {
        response.error = curl_easy_strerror(code);
    }
    else {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.status);
    }

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return response;
}

struct ProgressState {
    const std::function<void(int)>* on_percent = nullptr;
    int last = -1;
};

int progress_cb(void* user, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
    auto* state = static_cast<ProgressState*>(user);
    (void)dltotal; (void)dlnow;
    if (state && state->on_percent && *state->on_percent && ultotal > 0) {
        int percent = static_cast<int>((ulnow * 100) / ultotal);
        if (percent > 99) percent = 99;
        if (percent > state->last) {
            state->last = percent;
            (*state->on_percent)(percent);
        }
    }
    return 0;
}

HttpResponse http_upload_multipart(const std::string& url, const std::string& token,
                                   const std::string& file_path, const std::string& filename,
                                   ProgressState* progress) {
    HttpResponse response;
    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        response.error = "cannot initialize curl";
        return response;
    }
    struct curl_slist* headers = nullptr;
    if (!token.empty()) {
        headers = curl_slist_append(headers, ("Authorization: Bearer " + token).c_str());
    }
    headers = curl_slist_append(headers, "Expect:");

    curl_mime* form = curl_mime_init(curl);
    curl_mimepart* part = curl_mime_addpart(form);
    curl_mime_name(part, "file");
    curl_mime_filedata(part, file_path.c_str());
    curl_mime_filename(part, filename.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    BodyContext ctx{&response.body, false};
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, form);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 600L);
    if (progress) {
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress_cb);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, progress);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    }

    const CURLcode code = curl_easy_perform(curl);
    if (ctx.overflow) {
        response.error = "response exceeds 4 MiB";
    }
    else if (code != CURLE_OK) {
        response.error = curl_easy_strerror(code);
    }
    else {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.status);
    }
    curl_mime_free(form);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return response;
}

bool is_success(long status) {
    return status >= 200 && status < 300;
}

std::string truncate(const std::string& text, std::size_t limit) {
    return text.size() <= limit ? text : text.substr(0, limit);
}

std::string join_url(const std::string& base_url, const std::string& path) {
    std::string base = base_url;
    while (!base.empty() && base.back() == '/') {
        base.pop_back();
    }
    return base + path;
}

std::string percent_encode(const std::string& value) {
    static const char* const kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size());
    for (char c : value) {
        const unsigned char uc = static_cast<unsigned char>(c);
        const bool unreserved = (uc >= 'A' && uc <= 'Z') || (uc >= 'a' && uc <= 'z') ||
                                (uc >= '0' && uc <= '9') || c == '-' || c == '_' || c == '.' ||
                                c == '~';
        if (unreserved) {
            out += c;
        }
        else {
            out += '%';
            out += kHex[(uc >> 4) & 0xfu];
            out += kHex[uc & 0xfu];
        }
    }
    return out;
}

std::string json_compact(cJSON* value) {
    char* text = cJSON_PrintUnformatted(value);
    std::string out = text != nullptr ? text : "";
    if (text != nullptr) {
        cJSON_free(text);
    }
    return out;
}

bool json_number(const cJSON* object, const char* key, long long* out) {
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    *out = static_cast<long long>(item->valuedouble);
    return true;
}

std::string http_failure(const char* what, const HttpResponse& response) {
    std::string text = std::string(what) + " failed: HTTP " + std::to_string(response.status);
    const std::string body = truncate(response.body, 500);
    if (!body.empty()) {
        text += " " + body;
    }
    return text;
}

} // namespace

std::string sha256_hex(const std::string& data) {
    Sha256 hash;
    hash.update(reinterpret_cast<const unsigned char*>(data.data()), data.size());
    return hash.final_hex();
}

std::string sha256_file_hex(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        return {};
    }
    Sha256 hash;
    std::vector<unsigned char> block(64 * 1024);
    while (true) {
        file.read(reinterpret_cast<char*>(block.data()), static_cast<std::streamsize>(block.size()));
        const std::streamsize got = file.gcount();
        if (got > 0) {
            hash.update(block.data(), static_cast<std::size_t>(got));
        }
        if (got < static_cast<std::streamsize>(block.size())) {
            break;
        }
    }
    return hash.final_hex();
}

UploadResult upload_capture_and_chat(const std::string& base_url, const std::string& token,
                                     const std::string& task_id, const std::string& file_path,
                                     const std::string& kind, const std::string& filename,
                                     bool send_chat, const UploadCallbacks& callbacks) {
    UploadResult result;
    ensure_curl();

    int last_percent = -1;
    const auto report = [&callbacks, &last_percent](int percent) {
        if (!callbacks.on_progress) {
            return;
        }
        const int clamped = std::max(0, std::min(100, percent));
        if (clamped > last_percent) {
            last_percent = clamped;
            callbacks.on_progress(clamped);
        }
    };
    report(0);

    if (base_url.empty()) {
        result.error = "server url is required";
        return result;
    }
    if (task_id.empty()) {
        result.error = "task id is required";
        return result;
    }
    if (file_path.empty()) {
        result.error = "capture path is required";
        return result;
    }

    std::error_code ec;
    const long long total = static_cast<long long>(std::filesystem::file_size(file_path, ec));
    if (ec) {
        result.error = "cannot stat " + file_path + ": " + ec.message();
        return result;
    }
    if (total <= 0) {
        result.error = "capture is empty";
        return result;
    }
    if (total > kMaxUploadBytes) {
        result.error = "capture exceeds the 512 MiB upload limit";
        return result;
    }
    result.sha256 = sha256_file_hex(file_path);
    if (result.sha256.empty()) {
        result.error = "cannot hash " + file_path;
        return result;
    }

    const std::string name =
        filename.empty() ? std::filesystem::path(file_path).filename().string() : filename;

    // ARTEX v0.7.2 upload endpoint: POST /api/chat/upload?scope=task&id=<id>,
    // multipart field "file" (repeatable), response {attachments:[{name,path,size,abs}]}.
    ProgressState progress;
    progress.on_percent = &callbacks.on_progress;
    const std::string upload_url = join_url(base_url, "/api/chat/upload?scope=task&id=" +
                                                         percent_encode(task_id));
    HttpResponse response = http_upload_multipart(upload_url, token, file_path, name, &progress);
    result.http_status = response.status;
    if (!response.error.empty()) {
        result.error = "upload: " + response.error;
        return result;
    }
    if (!is_success(response.status)) {
        result.error = http_failure("upload", response);
        return result;
    }

    cJSON* upload_json =
        cJSON_ParseWithLengthOpts(response.body.c_str(), response.body.size() + 1, nullptr, 1);
    if (upload_json == nullptr || !cJSON_IsObject(upload_json)) {
        cJSON_Delete(upload_json);
        result.error = "upload returned invalid JSON";
        return result;
    }
    cJSON* attachments = cJSON_GetObjectItemCaseSensitive(upload_json, "attachments");
    cJSON* attachment = cJSON_IsArray(attachments) ? cJSON_GetArrayItem(attachments, 0) : nullptr;
    if (!cJSON_IsObject(attachment)) {
        cJSON_Delete(upload_json);
        result.error = "upload returned no attachment";
        return result;
    }
    cJSON* attachment_copy = cJSON_Duplicate(attachment, 1);
    cJSON* chat_attachment = send_chat ? cJSON_Duplicate(attachment, 1) : nullptr;
    cJSON_Delete(upload_json);
    const std::string attachment_json = json_compact(attachment_copy);
    cJSON_Delete(attachment_copy);
    long long reported_size = 0;
    if (chat_attachment != nullptr && json_number(chat_attachment, "size", &reported_size) &&
        reported_size != total) {
        cJSON_Delete(chat_attachment);
        result.error = "upload size mismatch";
        return result;
    }
    result.attachment_json = attachment_json;
    result.chunks = 1;
    report(100);

    if (send_chat) {
        cJSON* chat_body = cJSON_CreateObject();
        const std::string message = "ARTEX Pocket field capture uploaded: " + name + " (" + kind +
                                    "). Analyze it within the task scope and record findings with "
                                    "evidence.";
        cJSON_AddStringToObject(chat_body, "message", message.c_str());
        cJSON* chat_attachments = cJSON_CreateArray();
        cJSON_AddItemToArray(chat_attachments, chat_attachment);
        cJSON_AddItemToObject(chat_body, "attachments", chat_attachments);
        const std::string chat_text = json_compact(chat_body);
        cJSON_Delete(chat_body);

        response = http_send(join_url(base_url, "/api/chat?task=" + percent_encode(task_id)), token,
                             "POST", "application/json", chat_text.data(), chat_text.size());
        result.http_status = response.status;
        if (!response.error.empty()) {
            result.error = "chat: " + response.error;
            return result;
        }
        if (!is_success(response.status)) {
            result.error = http_failure("chat", response);
            return result;
        }
    }

    result.ok = true;
    return result;
}

} // namespace platform
