#pragma once

#include <string>

struct cJSON;

namespace model {

// True when a header name (case-insensitive) carries credentials: Authorization,
// Proxy-Authorization, Cookie, Set-Cookie, X-Api-Key, X-Auth-Token, Api-Key, or
// any name containing "authorization"/"cookie". Shared by the text masker, the
// JSON header walker and the traffic ingest builder.
bool is_sensitive_header_name(const std::string& name);

// Replaces values for sensitive headers (Authorization, Cookie, Set-Cookie,
// X-Api-Key, Proxy-Authorization; case-insensitive) with ***. Handles both
// \r\n and \n line endings (preserved verbatim) and preserves other headers
// verbatim. Bearer/Basic tokens inside Authorization-like lines are masked.
std::string mask_headers(const std::string& raw_headers);

// Walks a header JSON object/array in place and replaces the value of every
// sensitive header key with "***". Non-string scalar values are stringified.
// Use this for structured header fields (ARTEX exchange requestHeaders /
// responseHeaders); do NOT feed pretty-printed JSON to mask_headers().
void mask_header_json(cJSON* headers);

// Same masking for a header value that is either an object/array (masked in
// place then printed compactly) or a raw header string (run through
// mask_headers). Returns the safe-to-display text.
std::string mask_header_field(const cJSON* headers);

}  // namespace model
