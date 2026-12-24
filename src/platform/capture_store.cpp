// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/capture_store.h"

#include "cJSON.h"
#include "platform/paths.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>

#include <fcntl.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace platform {
namespace {

std::atomic<unsigned long> tmp_counter{0};

void set_error(std::string* error, const std::string& text) {
    if (error != nullptr) {
        *error = text;
    }
}

bool safe_component(const std::string& value) {
    if (value.empty() || value.size() > 64 || value == "." || value == "..") {
        return false;
    }
    for (char c : value) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) == 0 && c != '.' && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

// Leading dots are dropped; "" means "no extension" and is also returned for
// an extension containing anything but [A-Za-z0-9].
std::string normalize_extension(const std::string& extension) {
    std::size_t start = 0;
    while (start < extension.size() && extension[start] == '.') {
        ++start;
    }
    const std::string ext = extension.substr(start);
    for (char c : ext) {
        if (std::isalnum(static_cast<unsigned char>(c)) == 0) {
            return {};
        }
    }
    return ext;
}

std::string json_string(const cJSON* object, const char* key) {
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (cJSON_IsString(item) && item->valuestring != nullptr) {
        return item->valuestring;
    }
    return {};
}

long long json_number(const cJSON* object, const char* key) {
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (cJSON_IsNumber(item)) {
        return static_cast<long long>(item->valuedouble);
    }
    return 0;
}

std::string manifest_line(const model::CaptureFile& entry) {
    cJSON* object = cJSON_CreateObject();
    cJSON_AddStringToObject(object, "id", entry.id.c_str());
    cJSON_AddStringToObject(object, "category", entry.category.c_str());
    cJSON_AddStringToObject(object, "kind", entry.kind.c_str());
    cJSON_AddStringToObject(object, "path", entry.path.c_str());
    cJSON_AddNumberToObject(object, "bytes", static_cast<double>(entry.bytes));
    cJSON_AddNumberToObject(object, "created", static_cast<double>(entry.created_unix));
    cJSON_AddStringToObject(object, "task_id", entry.task_id.c_str());
    cJSON_AddItemToObject(object, "synced", cJSON_CreateBool(entry.synced ? 1 : 0));
    char* text = cJSON_PrintUnformatted(object);
    std::string line = text != nullptr ? text : "";
    if (text != nullptr) {
        cJSON_free(text);
    }
    cJSON_Delete(object);
    return line;
}

bool parse_manifest_line(const std::string& line, model::CaptureFile* out) {
    // The length must cover the terminating NUL that require_null_terminated
    // checks for.
    cJSON* root = cJSON_ParseWithLengthOpts(line.c_str(), line.size() + 1, nullptr, 1);
    if (root == nullptr || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    model::CaptureFile entry;
    entry.id = json_string(root, "id");
    if (entry.id.empty()) {
        cJSON_Delete(root);
        return false;
    }
    entry.category = json_string(root, "category");
    entry.kind = json_string(root, "kind");
    entry.path = json_string(root, "path");
    entry.bytes = json_number(root, "bytes");
    entry.created_unix = json_number(root, "created");
    entry.task_id = json_string(root, "task_id");
    const cJSON* synced = cJSON_GetObjectItemCaseSensitive(root, "synced");
    entry.synced = cJSON_IsTrue(synced) != 0 || (cJSON_IsNumber(synced) && synced->valuedouble != 0.0);
    cJSON_Delete(root);
    *out = entry;
    return true;
}

bool append_line(const std::string& path, const std::string& line, std::string* error) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) {
        set_error(error, "cannot open " + path + ": " + std::strerror(errno));
        return false;
    }
    const std::string payload = line + "\n";
    std::size_t written = 0;
    while (written < payload.size()) {
        const ssize_t n = ::write(fd, payload.data() + written, payload.size() - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            set_error(error, "cannot write " + path + ": " + std::strerror(errno));
            ::close(fd);
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    if (::close(fd) != 0) {
        set_error(error, "cannot close " + path + ": " + std::strerror(errno));
        return false;
    }
    return true;
}

// True when `path` (normalized lexically) is below `root` or `root/captures`.
// Used before unlinking manifest paths: a tampered/corrupt manifest must never
// make the app delete a file outside its captures tree.
bool path_inside_root(const std::string& path, const std::string& root) {
    if (path.empty() || root.empty()) {
        return false;
    }
    std::error_code ec;
    const std::filesystem::path normalized = std::filesystem::weakly_canonical(path, ec).lexically_normal();
    if (ec) {
        return false;
    }
    std::error_code rec;
    const std::filesystem::path root_canon = std::filesystem::weakly_canonical(root, rec).lexically_normal();
    if (rec) {
        return false;
    }
    const std::string p = normalized.lexically_normal().string();
    const std::string r = root_canon.lexically_normal().string();
    if (p == r) {
        return false;
    }
    return p.rfind(r + "/", 0) == 0;
}

// Unlinks a capture file; a file that is already gone counts as removed.
// Refuses anything outside the capture root.
bool unlink_capture(const std::string& path, const std::string& root, std::string* error) {
    if (path.empty()) {
        return true;
    }
    if (!path_inside_root(path, root)) {
        set_error(error, "refusing to delete outside captures: " + path);
        return false;
    }
    if (::unlink(path.c_str()) != 0 && errno != ENOENT) {
        set_error(error, "cannot delete " + path + ": " + std::strerror(errno));
        return false;
    }
    return true;
}

} // namespace

std::string data_root_dir() {
    return data_root();
}

bool ensure_dirs(const std::string& dir, std::string* error) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        set_error(error, "cannot create " + dir + ": " + ec.message());
        return false;
    }
    if (!std::filesystem::is_directory(dir, ec)) {
        set_error(error, dir + " is not a directory");
        return false;
    }
    return true;
}

bool write_text_file(const std::string& path, const std::string& content, std::string* error) {
    if (path.empty()) {
        set_error(error, "empty path");
        return false;
    }
    std::error_code ec;
    const std::filesystem::path parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            set_error(error, "cannot create " + parent.string() + ": " + ec.message());
            return false;
        }
    }

    // Unique temp name in the same directory, created O_EXCL|O_NOFOLLOW so a
    // pre-planted symlink cannot redirect the write and concurrent writers
    // cannot clobber each other.
    const std::string tmp = path + ".tmp." + std::to_string(::getpid()) + "." + std::to_string(++tmp_counter);
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        set_error(error, "cannot create " + tmp + ": " + std::strerror(errno));
        return false;
    }
    std::size_t written = 0;
    while (written < content.size()) {
        const ssize_t n = ::write(fd, content.data() + written, content.size() - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            set_error(error, "cannot write " + tmp + ": " + std::strerror(errno));
            ::close(fd);
            ::unlink(tmp.c_str());
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    if (::fsync(fd) != 0) {
        set_error(error, "cannot flush " + tmp + ": " + std::strerror(errno));
        ::close(fd);
        ::unlink(tmp.c_str());
        return false;
    }
    if (::close(fd) != 0) {
        set_error(error, "cannot close " + tmp + ": " + std::strerror(errno));
        ::unlink(tmp.c_str());
        return false;
    }
    if (::rename(tmp.c_str(), path.c_str()) != 0) {
        set_error(error, "cannot rename " + tmp + ": " + std::strerror(errno));
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

bool write_csv_file(const std::string& path, const std::vector<std::string>& header,
                    const std::vector<std::vector<std::string>>& rows, std::string* error) {
    std::string text;
    const auto append_row = [&text](const std::vector<std::string>& fields) {
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (i != 0) {
                text += ',';
            }
            text += model::csv_escape(fields[i]);
        }
        text += '\n';
    };
    if (!header.empty()) {
        append_row(header);
    }
    for (const auto& row : rows) {
        append_row(row);
    }
    return write_text_file(path, text, error);
}

CaptureStore::CaptureStore(std::string root) : root_(std::move(root)) {}

std::string CaptureStore::manifest_path() const {
    return root_ + "/manifest.jsonl";
}

bool CaptureStore::load(std::vector<model::CaptureFile>* entries, std::string* error) const {
    entries->clear();
    const std::string path = manifest_path();
    std::ifstream in(path);
    if (!in.is_open()) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            set_error(error, "cannot read " + path);
            return false;
        }
        return true; // no manifest yet: no captures
    }
    std::string line;
    while (std::getline(in, line)) {
        if (line.find_first_not_of(" \t\r\n") == std::string::npos) {
            continue;
        }
        model::CaptureFile entry;
        if (!parse_manifest_line(line, &entry)) {
            continue; // skip a torn or foreign line
        }
        const auto existing = std::find_if(entries->begin(), entries->end(),
                                           [&entry](const model::CaptureFile& other) {
                                               return other.id == entry.id;
                                           });
        if (existing != entries->end()) {
            *existing = entry; // a later line for the same id wins
        }
        else {
            entries->push_back(entry);
        }
    }
    return true;
}

bool CaptureStore::rewrite(const std::vector<model::CaptureFile>& entries, std::string* error) const {
    std::string text;
    for (const auto& entry : entries) {
        text += manifest_line(entry);
        text += '\n';
    }
    return write_text_file(manifest_path(), text, error);
}

std::string CaptureStore::new_capture_path(const std::string& category, const std::string& kind,
                                           const std::string& extension, std::string* error) {
    if (!safe_component(category) || !safe_component(kind)) {
        set_error(error, "unsafe capture category or kind");
        return {};
    }
    const std::string ext = normalize_extension(extension);
    if (!extension.empty() && ext.empty()) {
        set_error(error, "unsafe capture extension");
        return {};
    }
    const std::string dir = root_ + "/" + category;
    if (!ensure_dirs(dir, error)) {
        return {};
    }

    const long long now = static_cast<long long>(std::time(nullptr));
    const int pid = static_cast<int>(::getpid());
    std::string id = model::make_capture_id(category, kind, now, pid);
    std::string path = dir + "/" + id + (ext.empty() ? "" : "." + ext);
    int suffix = 1;
    while (std::filesystem::exists(path)) {
        id = model::make_capture_id(category, kind, now, pid) + "-" + std::to_string(suffix++);
        path = dir + "/" + id + (ext.empty() ? "" : "." + ext);
    }
    return path;
}

bool CaptureStore::write_csv(const std::string& path, const std::vector<std::string>& header,
                             const std::vector<std::vector<std::string>>& rows, std::string* error) {
    return write_csv_file(path, header, rows, error);
}

bool CaptureStore::write_text(const std::string& path, const std::string& content,
                              std::string* error) {
    return write_text_file(path, content, error);
}

bool CaptureStore::append_manifest(const model::CaptureFile& entry, std::string* error) {
    if (entry.id.empty()) {
        set_error(error, "capture id is required");
        return false;
    }
    if (!ensure_dirs(root_, error)) {
        return false;
    }
    const std::string line = manifest_line(entry);
    if (line.empty()) {
        set_error(error, "cannot serialize capture manifest entry");
        return false;
    }
    return append_line(manifest_path(), line, error);
}

std::vector<model::CaptureFile> CaptureStore::list(std::string* error) const {
    std::vector<model::CaptureFile> entries;
    if (!load(&entries, error)) {
        return {};
    }
    std::sort(entries.begin(), entries.end(), [](const model::CaptureFile& a, const model::CaptureFile& b) {
        if (a.created_unix != b.created_unix) {
            return a.created_unix > b.created_unix;
        }
        return a.id > b.id;
    });
    return entries;
}

bool CaptureStore::update_synced(const std::string& id, bool synced, const std::string& task_id,
                                 std::string* error) {
    std::vector<model::CaptureFile> entries;
    if (!load(&entries, error)) {
        return false;
    }
    const auto existing = std::find_if(entries.begin(), entries.end(),
                                       [&id](const model::CaptureFile& entry) { return entry.id == id; });
    if (existing == entries.end()) {
        set_error(error, "capture not found: " + id);
        return false;
    }
    existing->synced = synced;
    existing->task_id = task_id;
    return rewrite(entries, error);
}

bool CaptureStore::remove_file(const std::string& id, bool force, std::string* error) {
    std::vector<model::CaptureFile> entries;
    if (!load(&entries, error)) {
        return false;
    }
    const auto existing = std::find_if(entries.begin(), entries.end(),
                                       [&id](const model::CaptureFile& entry) { return entry.id == id; });
    if (existing == entries.end()) {
        set_error(error, "capture not found: " + id);
        return false;
    }
    if (!existing->synced && !force) {
        set_error(error, "capture is not synced yet: " + id);
        return false;
    }
    if (!unlink_capture(existing->path, root_, error)) {
        return false;
    }
    entries.erase(existing);
    return rewrite(entries, error);
}

int CaptureStore::prune(int days, long long now_unix, bool force, std::string* error) {
    if (days < 0) {
        set_error(error, "prune days must not be negative");
        return -1;
    }
    std::vector<model::CaptureFile> entries;
    if (!load(&entries, error)) {
        return -1;
    }
    const long long cutoff = now_unix - static_cast<long long>(days) * 86400LL;

    std::vector<model::CaptureFile> kept;
    kept.reserve(entries.size());
    int removed = 0;
    for (const auto& entry : entries) {
        const bool expired = entry.created_unix < cutoff;
        if (!expired || (!entry.synced && !force)) {
            kept.push_back(entry);
            continue;
        }
        if (!unlink_capture(entry.path, root_, error)) {
            kept.push_back(entry); // keep the row when the file survives
            continue;
        }
        ++removed;
    }
    if (removed > 0 && !rewrite(kept, error)) {
        return -1;
    }
    return removed;
}

long long CaptureStore::free_bytes(const std::string& dir) const {
    struct statvfs vfs {};
    if (::statvfs(dir.c_str(), &vfs) != 0) {
        return -1;
    }
    return static_cast<long long>(vfs.f_bavail) * static_cast<long long>(vfs.f_frsize);
}

} // namespace platform
