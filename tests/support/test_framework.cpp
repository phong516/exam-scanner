// Self-test of the minimal test harness: verifies that check macros and
// the failure counter behave correctly before any real logic depends on
// them.

#include "TestMacros.hpp"

EXAM_TEST_CASE(reportCheckCountsFailures)
{
    ::exam_scanner::test::failureCount() = 0;

    // A failed check must increment the counter exactly once.
    ::exam_scanner::test::reportCheck(false, "synthetic-failure", __FILE__, __LINE__);
    EXPECT_EQ(::exam_scanner::test::failureCount(), 1);

    // A passing check must not increment it further.
    ::exam_scanner::test::reportCheck(true, "synthetic-success", __FILE__, __LINE__);
    EXPECT_EQ(::exam_scanner::test::failureCount(), 1);

    // Discard the synthetic failure so this test case reports as passed.
    ::exam_scanner::test::failureCount() = 0;
}

EXAM_TEST_CASE(expectedMacrosEvaluateTheirOperands)
{
    int evaluations = 0;
    const auto sideEffect = [&evaluations] {
        ++evaluations;
        return true;
    };

    EXPECT_TRUE(sideEffect());
    EXPECT_EQ(evaluations, 1);
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
