#include "test_support.h"

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int ran = 0;
    for (const auto& test : test_registry()) {
        if (filter && std::strstr(test.name, filter) == nullptr) {
            continue;
        }
        const int before = test_failure_count();
        test.fn();
        ++ran;
        std::printf("%s %s\n", test_failure_count() == before ? "pass" : "FAIL", test.name);
    }
    if (ran == 0) {
        std::fprintf(stderr, "no tests matched\n");
        return 2;
    }
    if (test_failure_count() != 0) {
        std::fprintf(stderr, "%d failure(s) across %d test(s)\n", test_failure_count(), ran);
        return 1;
    }
    std::printf("all %d test(s) passed\n", ran);
    return 0;
}
