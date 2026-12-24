// Minimal host test harness (no external framework).
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& test_registry() {
    static std::vector<TestCase> tests;
    return tests;
}

inline int& test_failure_count() {
    static int failures = 0;
    return failures;
}

inline bool register_test(const char* name, void (*fn)()) {
    test_registry().push_back({name, fn});
    return true;
}

template <typename T>
std::string test_to_string(const T& value) {
    std::ostringstream out;
    if constexpr (std::is_same_v<std::decay_t<T>, std::string>) {
        out << '"' << value << '"';
    } else if constexpr (std::is_same_v<std::decay_t<T>, bool>) {
        out << (value ? "true" : "false");
    } else if constexpr (std::is_enum_v<std::decay_t<T>>) {
        out << static_cast<long long>(value);
    } else {
        out << value;
    }
    return out.str();
}

inline void test_report_failure(const char* file, int line, const std::string& message) {
    std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, message.c_str());
    ++test_failure_count();
}

#define TEST(name)                                                              \
    static void test_func_##name();                                             \
    static bool test_reg_##name = register_test(#name, test_func_##name);       \
    static void test_func_##name()

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            test_report_failure(__FILE__, __LINE__, "CHECK(" #cond ")");        \
        }                                                                       \
    } while (0)

#define CHECK_EQ(a, b)                                                          \
    do {                                                                        \
        const auto& test_a = (a);                                               \
        const auto& test_b = (b);                                               \
        if (!(test_a == test_b)) {                                              \
            test_report_failure(__FILE__, __LINE__,                             \
                std::string("CHECK_EQ(" #a ", " #b "): ") +                     \
                test_to_string(test_a) + " != " + test_to_string(test_b));      \
        }                                                                       \
    } while (0)

#define CHECK_FALSE(cond) CHECK(!(cond))
