#include "test_support.h"

#include "model/activity_store.h"

#include <string>

TEST(activity_store_appends_dedups_and_advances_cursor) {
    model::ActivityStore store;
    CHECK(store.apply(R"({"id":"1","kind":"planner","session":"plan","text":"start"})"));
    CHECK(store.apply(R"({"id":"2","kind":"worker","session":"intent:1","text":"curl"})"));
    CHECK(store.apply(R"({"id":"2","kind":"worker","session":"intent:1","text":"curl dup"})"));
    CHECK_EQ(store.size(), 2u);
    CHECK_EQ(store.entries()[1].text, std::string("curl"));
    CHECK_EQ(store.cursor(), std::string("2"));
    CHECK_EQ(store.error_count(), 0);
}

TEST(activity_store_bounded_ring_keeps_newest_200) {
    model::ActivityStore store;
    for (int i = 0; i < 250; ++i) {
        store.apply("{\"id\":\"" + std::to_string(i) + "\",\"kind\":\"worker\",\"text\":\"t\"}");
    }
    CHECK_EQ(store.size(), 200u);
    CHECK_EQ(store.entries().front().id, std::string("50"));
    CHECK_EQ(store.entries().back().id, std::string("249"));
    CHECK_EQ(store.cursor(), std::string("249"));
}

TEST(activity_store_malformed_json_increments_errors) {
    model::ActivityStore store;
    CHECK_FALSE(store.apply("{not json"));
    CHECK_FALSE(store.apply("[]"));
    CHECK_EQ(store.error_count(), 2);
    CHECK_EQ(store.size(), 0u);
}

TEST(activity_store_apply_list_and_since) {
    model::ActivityStore store;
    model::ActivityListDto list;
    list.items.push_back({"1", "plan", "plan", "hello", "", 0, 0});
    list.items.push_back({"2", "worker", "main", "world", "", 0, 0});
    list.cursor = "2";
    store.apply_list(list);
    CHECK_EQ(store.size(), 2u);
    CHECK_EQ(store.cursor(), std::string("2"));
    store.set_since("9");
    CHECK_EQ(store.cursor(), std::string("9"));
    store.clear();
    CHECK_EQ(store.size(), 0u);
    CHECK_EQ(store.cursor(), std::string(""));
}

TEST(activity_store_format_row_and_kind) {
    model::ActivityDto a;
    a.id = "5";
    a.kind = "worker";
    a.session = "intent:1";
    a.text = "nmap scan";
    const std::string row = model::ActivityStore::format_row(a);
    CHECK(row.find("worker") != std::string::npos);
    CHECK(row.find("nmap scan") != std::string::npos);
    CHECK(std::string(model::ActivityStore::kind_name("worker")).size() > 0);
}

TEST(activity_store_huge_numeric_ids_do_not_throw) {
    model::ActivityStore store;
    CHECK(store.apply(R"({"id":"1","kind":"worker","text":"a"})"));
    // 30-digit id: larger than LLONG_MAX; must not throw and must win.
    CHECK(store.apply(R"({"id":"999999999999999999999999999999","kind":"worker","text":"b"})"));
    CHECK_EQ(store.cursor(), std::string("999999999999999999999999999999"));
    CHECK(store.apply(R"({"id":"999999999999999999999999999998","kind":"worker","text":"c"})"));
    CHECK_EQ(store.cursor(), std::string("999999999999999999999999999999"));
    CHECK(store.apply(R"({"id":"1000000000000000000000000000000","kind":"worker","text":"d"})"));
    CHECK_EQ(store.cursor(), std::string("1000000000000000000000000000000"));
}
