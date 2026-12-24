#include "test_support.h"

#include "model/chat_util.h"

TEST(chat_body_requires_non_empty_message) {
    CHECK_EQ(model::build_chat_body(""), std::string(""));
    CHECK_EQ(model::build_chat_body("   "), std::string(""));
    const std::string body = model::build_chat_body("hello \"world\"");
    CHECK(body.find("\"message\":\"hello \\\"world\\\"\"") != std::string::npos);
}

TEST(chat_body_with_attachments_array) {
    const std::string body = model::build_chat_body("analyze", R"([{"name":"a.pcap"}])");
    CHECK(body.find("\"attachments\":[{\"name\":\"a.pcap\"}]") != std::string::npos);
    CHECK_EQ(model::build_chat_body("", "[]"), std::string(""));
}

TEST(chat_and_report_urls_encode_task_id) {
    CHECK_EQ(model::build_chat_url("7"), std::string("/api/chat?task=7"));
    CHECK_EQ(model::build_report_url("7"), std::string("/api/report?task=7"));
    CHECK(model::build_chat_url("a b").find("a%20b") != std::string::npos);
}
