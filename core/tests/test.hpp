// A minimal test runner: no third-party code.
//
//   TEST(group, name) { CHECK(a == b); CHECK_NEAR(x, y, 1e-9); }
//
// `onlooker_tests [group]` runs every test, or those of one group.
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace test {

struct Case {
    const char* group;
    const char* name;
    void (*run)();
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
    Register(const char* group, const char* name, void (*run)()) { cases().push_back({group, name, run}); }
};

inline void fail(const char* file, int line, const std::string& what) {
    failures()++;
    std::printf("    %s:%d: %s\n", file, line, what.c_str());
}

}  // namespace test

#define TEST(group, name)                                                       \
    static void test_##group##_##name();                                        \
    static test::Register register_##group##_##name(#group, #name, test_##group##_##name); \
    static void test_##group##_##name()

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) test::fail(__FILE__, __LINE__, "CHECK(" #condition ")"); \
    } while (0)

#define CHECK_NEAR(actual, expected, tolerance)                                 \
    do {                                                                        \
        double a_ = (actual), e_ = (expected), t_ = (tolerance);                \
        if (!(std::fabs(a_ - e_) <= t_)) {                                      \
            char b_[256];                                                       \
            std::snprintf(b_, sizeof b_, "%s = %.9g, expected %.9g within %.3g", #actual, a_, e_, t_); \
            test::fail(__FILE__, __LINE__, b_);                                 \
        }                                                                       \
    } while (0)
