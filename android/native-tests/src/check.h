// Tiny test harness: named cases, CHECK macros that keep going, non-zero exit on failure.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace check {

struct Case {
    const char* name;
    std::function<void()> body;
};
inline std::vector<Case>& cases() {
    static std::vector<Case> all;
    return all;
}
inline int& failures() {
    static int n = 0;
    return n;
}
struct Register {
    Register(const char* name, std::function<void()> body) { cases().push_back({name, std::move(body)}); }
};
inline void report(bool ok, const char* expr, const char* file, int line, const std::string& detail) {
    if (ok) return;
    ++failures();
    std::printf("    FAIL %s:%d  %s  %s\n", file, line, expr, detail.c_str());
}
// Arguments: part of a name; and which share of these cases to run, as in 1 3 for the second third.
inline int runAll(int argc, char** argv) {
    int failedCases = 0, ran = 0, found = 0;
    const int share = argc > 3 ? std::atoi(argv[2]) : 0, shares = argc > 3 ? std::atoi(argv[3]) : 1;
    for (const Case& c : cases()) {
        if (argc > 1 && !std::strstr(c.name, argv[1])) continue;
        if (found++ % shares != share) continue;
        const int before = failures();
        std::printf("[ RUN  ] %s\n", c.name);
        std::fflush(stdout);
        c.body();
        const bool ok = failures() == before;
        std::printf("[ %s ] %s\n", ok ? " OK " : "FAIL", c.name);
        std::fflush(stdout);
        failedCases += !ok;
        ++ran;
    }
    std::printf("%d of %d cases passed\n", ran - failedCases, ran);
    return failedCases || ran == 0 ? 1 : 0;
}

}  // namespace check

#define TEST_CAT2(a, b) a##b
#define TEST_CAT(a, b) TEST_CAT2(a, b)
#define TEST(name)                                                                  \
    static void TEST_CAT(test_, __LINE__)();                                        \
    static check::Register TEST_CAT(reg_, __LINE__)(name, TEST_CAT(test_, __LINE__)); \
    static void TEST_CAT(test_, __LINE__)()
#define CHECK(cond) check::report((cond), #cond, __FILE__, __LINE__, "")
#define CHECK_LT(a, b) \
    do { const double a_ = double(a), b_ = double(b); \
         check::report(a_ < b_, #a " < " #b, __FILE__, __LINE__, std::to_string(a_) + " vs " + std::to_string(b_)); } while (0)
#define CHECK_NEAR(a, b, tol) \
    do { const double a_ = double(a), b_ = double(b); \
         check::report(std::abs(a_ - b_) <= (tol), #a " ~ " #b, __FILE__, __LINE__, std::to_string(a_) + " vs " + std::to_string(b_)); } while (0)
