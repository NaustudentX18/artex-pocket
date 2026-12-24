#include "mask.h"

#include "cJSON.h"

#include <cctype>
#include <string>
#include <vector>

namespace model {

namespace {

std::string to_lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool is_sensitive(const std::string& name_lower) {
    return name_lower == "authorization" || name_lower == "cookie" || name_lower == "set-cookie" ||
           name_lower == "x-api-key" || name_lower == "proxy-authorization" ||
           name_lower == "x-auth-token" || name_lower == "api-key";
}

}  // namespace

bool is_sensitive_header_name(const std::string& name) {
    const std::string lower = to_lower(name);
    return is_sensitive(lower) || lower.find("authorization") != std::string::npos ||
           lower.find("cookie") != std::string::npos;
}

std::string mask_headers(const std::string& raw_headers) {
    std::string out;
    out.reserve(raw_headers.size());
    size_t pos = 0;
    while (pos < raw_headers.size()) {
        // Find the end of the current line (handle \r\n and \n).
        size_t newline = raw_headers.find('\n', pos);
        const bool has_newline = newline != std::string::npos;
        const size_t raw_end = has_newline ? newline : raw_headers.size();
        size_t content_end = raw_end;
        bool had_cr = false;
        if (content_end > pos && raw_headers[content_end - 1] == '\r') {
            content_end -= 1;
            had_cr = true;
        }
        std::string line = raw_headers.substr(pos, content_end - pos);
        const size_t colon = line.find(':');
        if (colon != std::string::npos && !line.substr(0, colon).empty()) {
            const std::string name = to_lower(line.substr(0, colon));
            if (is_sensitive(name)) {
                out += line.substr(0, colon + 1);
                out += " ***";
            } else if (name.find("authorization") != std::string::npos) {
                // Authorization-like header: mask any Bearer/Basic credential.
                std::string masked = line;
                const std::string lower = to_lower(masked);
                size_t bearer = lower.find("bearer ");
                if (bearer != std::string::npos) {
                    masked = masked.substr(0, bearer + 7) + "***";
                } else if (lower.find("basic ") != std::string::npos) {
                    const size_t basic = lower.find("basic ");
                    masked = masked.substr(0, basic + 6) + "***";
                }
                out += masked;
            } else {
                out += line;
            }
        } else {
            out += line;
        }
        // Preserve the original line ending exactly: CRLF stays CRLF, a final
        // line without a newline gains none.
        if (has_newline) {
            out += had_cr ? "\r\n" : "\n";
            pos = newline + 1;
        } else {
            pos = raw_headers.size();
        }
    }
    return out;
}

void mask_header_json(cJSON* headers) {
    if (headers == nullptr) {
        return;
    }
    if (cJSON_IsArray(headers)) {
        cJSON* item = nullptr;
        cJSON_ArrayForEach(item, headers) {
            mask_header_json(item);
        }
        return;
    }
    if (!cJSON_IsObject(headers)) {
        return;
    }
    std::vector<std::string> secret_keys;
    std::vector<cJSON*> nested;
    for (cJSON* item = headers->child; item != nullptr; item = item->next) {
        if (item->string != nullptr && is_sensitive_header_name(item->string)) {
            if (!cJSON_IsString(item) || item->valuestring == nullptr ||
                std::string(item->valuestring) != "***") {
                secret_keys.emplace_back(item->string);
            }
        } else if (cJSON_IsObject(item) || cJSON_IsArray(item)) {
            nested.push_back(item);
        }
    }
    for (const std::string& key : secret_keys) {
        cJSON_ReplaceItemInObjectCaseSensitive(headers, key.c_str(), cJSON_CreateString("***"));
    }
    for (cJSON* item : nested) {
        mask_header_json(item);
    }
}

std::string mask_header_field(const cJSON* headers) {
    if (headers == nullptr) {
        return "";
    }
    if (cJSON_IsString(headers)) {
        return mask_headers(headers->valuestring ? headers->valuestring : "");
    }
    cJSON* copy = cJSON_Duplicate(headers, 1);
    if (copy == nullptr) {
        return "";
    }
    mask_header_json(copy);
    char* printed = cJSON_Print(copy);
    std::string text = printed != nullptr ? std::string(printed) : std::string();
    if (printed != nullptr) {
        cJSON_free(printed);
    }
    cJSON_Delete(copy);
    return text;
}

}  // namespace model
