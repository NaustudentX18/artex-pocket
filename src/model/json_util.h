#pragma once

#include <string>

struct cJSON;

namespace model {

// Parses JSON text. On success *out receives a cJSON tree the caller must
// delete with cJSON_Delete. On failure returns false and fills *error.
bool json_parse(const std::string& text, cJSON** out, std::string* error = nullptr);

// Compact (unformatted) JSON text of a cJSON value; "" when null.
std::string json_print_compact(const cJSON* value);

// Escapes a raw string so it can be embedded inside JSON quotes.
std::string json_escape(const std::string& s);

// RFC 3986 percent-encoding (unreserved: A-Za-z0-9 -_.~).
std::string url_encode(const std::string& s);

// Stringifies an id that may arrive as a JSON string or number.
std::string json_id(const cJSON* value);

std::string get_string(const cJSON* obj, const char* key, const std::string& def = "");
long long get_int64(const cJSON* obj, const char* key, long long def = 0);
int get_int(const cJSON* obj, const char* key, int def = 0);
double get_double(const cJSON* obj, const char* key, double def = 0.0);
bool get_bool(const cJSON* obj, const char* key, bool def = false);

// Single-key probes over a JSON document (parse, read, free).
bool json_bool(const std::string& json_text, const char* key, bool def = false);
long long json_int(const std::string& json_text, const char* key, long long def = 0);
std::string json_string(const std::string& json_text, const char* key, const std::string& def = "");

}  // namespace model