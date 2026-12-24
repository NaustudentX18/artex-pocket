#include "test_support.h"

#include "cJSON.h"
#include "model/mask.h"

TEST(mask_headers_masks_sensitive_case_insensitively) {
    const std::string raw =
        "Host: 192.168.4.34\r\n"
        "authorization: Bearer super-secret-token\r\n"
        "X-API-Key: key123\r\n"
        "Cookie: session=abc\r\n"
        "Set-Cookie: sid=xyz; HttpOnly\r\n"
        "Proxy-Authorization: Basic dXNlcjpwYXNz\r\n"
        "Content-Type: text/html\r\n";
    const std::string masked = model::mask_headers(raw);
    CHECK(masked.find("super-secret-token") == std::string::npos);
    CHECK(masked.find("key123") == std::string::npos);
    CHECK(masked.find("session=abc") == std::string::npos);
    CHECK(masked.find("sid=xyz") == std::string::npos);
    CHECK(masked.find("dXNlcjpwYXNz") == std::string::npos);
    CHECK(masked.find("Host: 192.168.4.34") != std::string::npos);
    CHECK(masked.find("Content-Type: text/html") != std::string::npos);
}

TEST(mask_headers_preserves_lf_lines) {
    const std::string raw = "Authorization: Bearer tok\nX-Test: keep\n";
    const std::string masked = model::mask_headers(raw);
    CHECK(masked.find("tok") == std::string::npos);
    CHECK(masked.find("X-Test: keep") != std::string::npos);
}

TEST(mask_headers_preserves_crlf_without_extra_blank_lines) {
    const std::string raw = "Host: a\r\nCookie: sid=abc\r\nX-Test: keep\r\n";
    const std::string masked = model::mask_headers(raw);
    // Exactly one line ending per input line: 3 CRLFs, nothing doubled.
    size_t crlf = 0;
    for (size_t i = 0; i + 1 < masked.size(); ++i) {
        if (masked[i] == '\r' && masked[i + 1] == '\n') ++crlf;
    }
    CHECK_EQ(crlf, size_t{3});
    CHECK(masked.find("sid=abc") == std::string::npos);
    CHECK(masked.find("Host: a\r\n") != std::string::npos);
    CHECK(masked.find("X-Test: keep\r\n") != std::string::npos);

    const std::string lf = "Host: a\nCookie: sid=abc\n";
    const std::string masked_lf = model::mask_headers(lf);
    CHECK_EQ(masked_lf.size(), size_t{20});
    CHECK(masked_lf.find("\n\n") == std::string::npos);
}

TEST(mask_headers_masks_basic_authorization) {
    const std::string masked = model::mask_headers("Authorization: Basic dXNlcjpwYXNz\r\n");
    CHECK(masked.find("dXNlcjpwYXNz") == std::string::npos);
    CHECK(masked.find("Authorization: ***") != std::string::npos);
    const std::string proxy = model::mask_headers("X-Custom-Authorization: Basic dXNlcjpwYXNz\r\n");
    CHECK(proxy.find("dXNlcjpwYXNz") == std::string::npos);
}

TEST(mask_header_field_masks_json_object_keys) {
    cJSON* headers = cJSON_Parse(
        R"({"Host":"192.168.4.34","Authorization":"Basic dXNlcjpwYXNz","Cookie":"sid=abc","Set-Cookie":"s=1","X-API-Key":"key123"})");
    CHECK(headers != nullptr);
    const std::string masked = model::mask_header_field(headers);
    CHECK(masked.find("dXNlcjpwYXNz") == std::string::npos);
    CHECK(masked.find("sid=abc") == std::string::npos);
    CHECK(masked.find("s=1") == std::string::npos);
    CHECK(masked.find("key123") == std::string::npos);
    CHECK(masked.find("192.168.4.34") != std::string::npos);
    // The caller's tree is untouched (mask_header_field works on a copy).
    CHECK(cJSON_GetObjectItemCaseSensitive(headers, "Cookie")->valuestring != nullptr);
    CHECK_EQ(std::string(cJSON_GetObjectItemCaseSensitive(headers, "Cookie")->valuestring), std::string("sid=abc"));
    cJSON_Delete(headers);
}

TEST(mask_header_field_handles_string_and_array) {
    cJSON* str = cJSON_CreateString("Cookie: sid=abc\r\nHost: x\r\n");
    const std::string masked = model::mask_header_field(str);
    CHECK(masked.find("sid=abc") == std::string::npos);
    CHECK(masked.find("Host: x") != std::string::npos);
    cJSON_Delete(str);

    cJSON* arr = cJSON_Parse(R"([{"Authorization":"Bearer tok"},{"Accept":"*/*"}])");
    const std::string arr_masked = model::mask_header_field(arr);
    CHECK(arr_masked.find("tok") == std::string::npos);
    CHECK(arr_masked.find("*/*") != std::string::npos);
    cJSON_Delete(arr);
}
