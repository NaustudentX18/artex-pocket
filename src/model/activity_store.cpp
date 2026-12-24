#include "activity_store.h"

#include "json_util.h"
#include "cJSON.h"

#include <algorithm>
#include <unordered_set>

namespace model {

namespace {
constexpr size_t kRingCap = 200;
constexpr size_t kSeenCap = 1000;

std::string strip_leading_zeros(const std::string& digits) {
    const size_t first = digits.find_first_not_of('0');
    return first == std::string::npos ? std::string("0") : digits.substr(first);
}
}  // namespace

ActivityStore::ActivityStore() = default;

bool ActivityStore::apply(const std::string& activity_json, std::string* error) {
    ActivityDto event{};
    cJSON* root = nullptr;
    if (!json_parse(activity_json, &root)) {
        if (error) {
            *error = "malformed activity JSON";
        }
        ++error_count_;
        return false;
    }
    event.id = json_id(cJSON_GetObjectItem(root, "id"));
    event.kind = get_string(root, "kind");
    event.session = get_string(root, "session");
    event.text = get_string(root, "text");
    event.detail = get_string(root, "detail");
    event.created_at = get_int64(root, "created_at");
    event.seq = get_int64(root, "seq");
    cJSON_Delete(root);

    if (event.id.empty()) {
        if (error) {
            *error = "activity entry without id";
        }
        ++error_count_;
        return false;
    }

    // Dedup by id.
    if (seen_.count(event.id)) {
        return true;
    }
    if (seen_.size() >= kSeenCap) {
        seen_.clear();
    }
    seen_.insert(event.id);

    // Preserve arrival order, drop oldest past the ring cap.
    entries_.push_back(event);
    if (entries_.size() > kRingCap) {
        entries_.erase(entries_.begin());
        // Evicted id may still be in seen_; the set is bounded at kSeenCap.
    }

    // Cursor advances to the newest event id: numeric compare when both
    // numeric, else replace.
    if (cursor_.empty()) {
        cursor_ = event.id;
    } else {
        bool old_numeric = !cursor_.empty() &&
                           cursor_.find_first_not_of("0123456789") == std::string::npos;
        bool new_numeric = !event.id.empty() && event.id.find_first_not_of("0123456789") == std::string::npos;
        if (old_numeric && new_numeric) {
            // Compare as arbitrary-length decimal strings (strip leading zeros,
            // longer wins; equal length: lexical). Never throws, unlike stoll.
            const std::string old_digits = strip_leading_zeros(cursor_);
            const std::string new_digits = strip_leading_zeros(event.id);
            const bool newer = new_digits.size() != old_digits.size()
                                   ? new_digits.size() > old_digits.size()
                                   : new_digits > old_digits;
            if (newer) {
                cursor_ = event.id;
            }
        } else {
            cursor_ = event.id;
        }
    }
    return true;
}

void ActivityStore::apply_list(const ActivityListDto& list) {
    for (const ActivityDto& event : list.items) {
        const std::string json = "{\"id\":\"" + json_escape(event.id) + "\",\"kind\":\"" +
                                 json_escape(event.kind) + "\",\"session\":\"" + json_escape(event.session) +
                                 "\",\"text\":\"" + json_escape(event.text) + "\",\"detail\":\"" +
                                 json_escape(event.detail) + "\",\"created_at\":" +
                                 std::to_string(event.created_at) + ",\"seq\":" + std::to_string(event.seq) + "}";
        apply(json, nullptr);
    }
}

void ActivityStore::set_since(const std::string& cursor) {
    cursor_ = cursor;
}

const std::string& ActivityStore::cursor() const {
    return cursor_;
}

const std::vector<ActivityDto>& ActivityStore::entries() const {
    return entries_;
}

size_t ActivityStore::size() const {
    return entries_.size();
}

void ActivityStore::clear() {
    entries_.clear();
    seen_.clear();
    cursor_.clear();
}

int ActivityStore::error_count() const {
    return error_count_;
}

std::string ActivityStore::format_row(const ActivityDto& a) {
    std::string out = "[" + a.kind + "] " + a.text;
    if (!a.session.empty()) {
        out += " (" + a.session + ")";
    }
    return out;
}

const char* ActivityStore::kind_name(const std::string& kind) {
    if (kind == "log") return "LOG";
    if (kind == "llm") return "LLM";
    if (kind == "tool") return "TOOL";
    if (kind == "goal") return "GOAL";
    if (kind == "chat") return "CHAT";
    if (kind == "system") return "SYS";
    if (kind == "error") return "ERR";
    if (kind == "status") return "STATUS";
    return "ACT";
}

}  // namespace model