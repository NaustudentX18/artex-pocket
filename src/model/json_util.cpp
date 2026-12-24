#include "json_util.h"

#include <cJSON.h>

#include <cstdlib>

namespace model {

bool json_parse(const std::string& text, cJSON** out, std::string* error) {
    cJSON* parsed = cJSON_ParseWithOpts(text.c_str(), nullptr, true);
    if (!parsed) {
        if (error) {
            *error = text.empty() ? "empty JSON" : "invalid JSON";
        }
        if (out) {
            *out = nullptr;
        }
        return false;
    }
    if (out) {
        *out = parsed;
    } else {
        cJSON_Delete(parsed);
    }
    return true;
}

std::string json_print_compact(const cJSON* value) {
    if (!value) {
        return "";
    }
    char* printed = cJSON_PrintUnformatted(value);
    if (!printed) {
        return "";
    }
    std::string out(printed);
    cJSON_free(printed);
    return out;
}

std::string json_escape(const std::string& s) {
    cJSON* item = cJSON_CreateString(s.c_str());
    if (!item) {
        return s;
    }
    char* printed = cJSON_PrintUnformatted(item);
    cJSON_Delete(item);
    if (!printed) {
        return s;
    }
    std::string out(printed);
    cJSON_free(printed);
    // cJSON_PrintUnformatted wraps the string in quotes; strip them.
    if (out.size() >= 2 && out.front() == '"' && out.back() == '"') {
        out.erase(out.begin());
        out.pop_back();
    }
    return out;
}

std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
        if (unreserved) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[(c >> 4) & 0x0F]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

std::string json_id(const cJSON* value) {
    if (!value) {
        return "";
    }
    if (cJSON_IsString(value)) {
        return value->valuestring ? value->valuestring : "";
    }
    if (cJSON_IsNumber(value)) {
        return json_print_compact(value);
    }
    if (cJSON_IsBool(value)) {
        return cJSON_IsTrue(value) ? "true" : "false";
    }
    return "";
}

std::string get_string(const cJSON* obj, const char* key, const std::string& def) {
    const cJSON* item = obj ? cJSON_GetObjectItem(obj, key) : nullptr;
    if (item && cJSON_IsString(item) && item->valuestring) {
        return item->valuestring;
    }
    return def;
}

long long get_int64(const cJSON* obj, const char* key, long long def) {
    const cJSON* item = obj ? cJSON_GetObjectItem(obj, key) : nullptr;
    if (item && cJSON_IsNumber(item)) {
        return static_cast<long long>(item->valuedouble);
    }
    return def;
}

int get_int(const cJSON* obj, const char* key, int def) {
    return static_cast<int>(get_int64(obj, key, def));
}

double get_double(const cJSON* obj, const char* key, double def) {
    const cJSON* item = obj ? cJSON_GetObjectItem(obj, key) : nullptr;
    if (item && cJSON_IsNumber(item)) {
        return item->valuedouble;
    }
    return def;
}

bool get_bool(const cJSON* obj, const char* key, bool def) {
    const cJSON* item = obj ? cJSON_GetObjectItem(obj, key) : nullptr;
    if (item && cJSON_IsTrue(item)) {
        return true;
    }
    if (item && cJSON_IsFalse(item)) {
        return false;
    }
    return def;
}

bool json_bool(const std::string& json_text, const char* key, bool def) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        return def;
    }
    const bool value = get_bool(root, key, def);
    cJSON_Delete(root);
    return value;
}

long long json_int(const std::string& json_text, const char* key, long long def) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        return def;
    }
    const long long value = get_int64(root, key, def);
    cJSON_Delete(root);
    return value;
}

std::string json_string(const std::string& json_text, const char* key, const std::string& def) {
    cJSON* root = nullptr;
    if (!json_parse(json_text, &root)) {
        return def;
    }
    const std::string value = get_string(root, key, def);
    cJSON_Delete(root);
    return value;
}

}  // namespace model