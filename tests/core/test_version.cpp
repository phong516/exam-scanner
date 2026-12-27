// Unit tests for exam_scanner::core version reporting.

#include <exam_scanner/core/version.hpp>

#include "TestMacros.hpp"

#include <string>

EXAM_TEST_CASE(versionStringMatchesCMakeProjectVersion)
{
    EXPECT_EQ(exam_scanner::core::versionString(),
              std::string(EXAM_SCANNER_TEST_EXPECTED_VERSION));
}

EXAM_TEST_CASE(versionNumberEncodesMajorMinorPatch)
{
    // 0.1.0 -> 0 * 10000 + 1 * 100 + 0 = 100
    EXPECT_EQ(exam_scanner::core::versionNumber(),
              EXAM_SCANNER_TEST_EXPECTED_VERSION_NUMBER);
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
