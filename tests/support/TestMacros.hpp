#pragma once

// Minimal, dependency-free test harness for the Exam Scanner test suite.
//
// Rationale: the most valuable unit tests (grading, answer-key parsing,
// recognition decisions) are pure C++ logic with no Qt/OpenCV
// dependencies, so they must be runnable with nothing but a C++17 compiler
// and CTest. This header provides just enough: self-registering test
// cases and check macros. If richer tooling is ever needed (fixtures,
// death tests, parameterized tests), migrating to GoogleTest or Qt Test
// is a mechanical change; see docs/TESTING.md.
//
// Usage:
//
//   EXAM_TEST_CASE(my_test_name)
//   {
//       EXPECT_EQ(answer, 42);
//   }
//
//   int main() { return exam_scanner::test::runAllTests(); }

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace exam_scanner::test {

struct TestCase {
    const char* name;
    void (*function)();
};

/// Registry of all EXAM_TEST_CASE functions in this executable.
inline std::vector<TestCase>& testRegistry()
{
    static std::vector<TestCase> registry;
    return registry;
}

/// Number of failed checks in the currently running test case.
/// Reset to zero at the start of every test case.
inline int& failureCount()
{
    static int count = 0;
    return count;
}

/// Records a failed check with source location.
inline void reportCheck(bool passed, const char* expression, const char* file, int line)
{
    if (!passed) {
        ++failureCount();
        std::fprintf(stderr, "    FAILED %s:%d: EXPECT %s\n", file, line, expression);
    }
}

/// Runs every registered test case; returns EXIT_SUCCESS when all pass.
inline int runAllTests()
{
    std::size_t failedTests = 0;

    for (const TestCase& test : testRegistry()) {
        failureCount() = 0;
        std::printf("[ RUN  ] %s\n", test.name);
        test.function();
        if (failureCount() > 0) {
            ++failedTests;
            std::printf("[ FAIL ] %s (%d failed check(s))\n", test.name, failureCount());
        } else {
            std::printf("[ PASS ] %s\n", test.name);
        }
    }

    const std::size_t totalTests = testRegistry().size();
    if (failedTests == 0) {
        std::printf("\nAll %zu test(s) passed.\n", totalTests);
        return EXIT_SUCCESS;
    }

    std::printf("\n%zu of %zu test(s) failed.\n", failedTests, totalTests);
    return EXIT_FAILURE;
}

} // namespace exam_scanner::test

// ---------------------------------------------------------------------------
// Macros
// ---------------------------------------------------------------------------

/// Defines a self-registering test function.
#define EXAM_TEST_CASE(testName)                                                \
    static void testName();                                                     \
    [[maybe_unused]] static const bool testName##_registered = [] {             \
        ::exam_scanner::test::testRegistry().push_back({#testName, &testName}); \
        return true;                                                            \
    }();                                                                        \
    static void testName()

/// Passes when `expression` is truthy.
#define EXPECT_TRUE(expression)                                              \
    ::exam_scanner::test::reportCheck(static_cast<bool>(expression),         \
                                      #expression, __FILE__, __LINE__)

/// Passes when `actual == expected`.
#define EXPECT_EQ(actual, expected)                                          \
    ::exam_scanner::test::reportCheck(                                       \
        (actual) == (expected),                                              \
        #actual " == " #expected, __FILE__, __LINE__)
