#pragma once
/**
 * @file test_harness.h
 * @brief Lightweight deterministic C++ test harness for Phase 1 automated verification.
 */

#include <stdio.h>
#include <string.h>
#include <vector>
#include <string>

namespace mscb {
namespace test {

struct TestStats {
    int passed = 0;
    int failed = 0;
    std::string currentTest;
};

inline TestStats& globalStats() {
    static TestStats s;
    return s;
}

using TestFn = void (*)();

struct TestCase {
    const char* suite;
    const char* name;
    TestFn fn;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}

struct AutoRegister {
    AutoRegister(const char* suite, const char* name, TestFn fn) {
        registry().push_back({suite, name, fn});
    }
};

inline int runAllTests() {
    auto& stats = globalStats();
    stats.passed = 0;
    stats.failed = 0;
    for (const auto& tc : registry()) {
        stats.currentTest = std::string(tc.suite) + "::" + tc.name;
        const int prevFailed = stats.failed;
        tc.fn();
        if (stats.failed == prevFailed) {
            ++stats.passed;
            printf("[PASS] %s\n", stats.currentTest.c_str());
        } else {
            printf("[FAIL] %s\n", stats.currentTest.c_str());
        }
    }
    printf("\n=== TEST SUMMARY: %d passed, %d failed (total %lu) ===\n",
           stats.passed, stats.failed, static_cast<unsigned long>(registry().size()));
    return stats.failed == 0 ? 0 : 1;
}

} // namespace test
} // namespace mscb

#define MSCB_TEST(suite, name) \
    static void test_##suite##_##name(); \
    static ::mscb::test::AutoRegister reg_##suite##_##name(#suite, #name, &test_##suite##_##name); \
    static void test_##suite##_##name()

#define EXPECT_TRUE(cond) \
    do { \
        if (!(cond)) { \
            ++::mscb::test::globalStats().failed; \
            printf("  ASSERT FAILED (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

#define EXPECT_FALSE(cond) EXPECT_TRUE(!(cond))

#define EXPECT_EQ(a, b) \
    do { \
        auto va = (a); \
        auto vb = (b); \
        if (!(va == vb)) { \
            ++::mscb::test::globalStats().failed; \
            printf("  ASSERT EQ FAILED (%s:%d): %s != %s\n", __FILE__, __LINE__, #a, #b); \
        } \
    } while (0)

#define EXPECT_STREQ(a, b) \
    do { \
        const char* sa = (a); \
        const char* sb = (b); \
        if (!sa || !sb || strcmp(sa, sb) != 0) { \
            ++::mscb::test::globalStats().failed; \
            printf("  ASSERT STREQ FAILED (%s:%d): \"%s\" != \"%s\"\n", \
                   __FILE__, __LINE__, sa ? sa : "(null)", sb ? sb : "(null)"); \
        } \
    } while (0)

#define EXPECT_CONTAINS(haystack, needle) \
    do { \
        const char* h = (haystack); \
        const char* n = (needle); \
        if (!h || !n || strstr(h, n) == nullptr) { \
            ++::mscb::test::globalStats().failed; \
            printf("  ASSERT CONTAINS FAILED (%s:%d): \"%s\" not found in \"%s\"\n", \
                   __FILE__, __LINE__, n ? n : "(null)", h ? h : "(null)"); \
        } \
    } while (0)

#define EXPECT_NOT_CONTAINS(haystack, needle) \
    do { \
        const char* h = (haystack); \
        const char* n = (needle); \
        if (!h || !n || strstr(h, n) != nullptr) { \
            ++::mscb::test::globalStats().failed; \
            printf("  ASSERT NOT_CONTAINS FAILED (%s:%d): \"%s\" unexpectedly found\n", \
                   __FILE__, __LINE__, n ? n : "(null)"); \
        } \
    } while (0)
