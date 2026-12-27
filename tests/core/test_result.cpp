// Unit tests for StudentResult aggregate computation.

#include <exam_scanner/core/result.hpp>

#include "TestMacros.hpp"

#include <string>
#include <vector>

using exam_scanner::core::QuestionResult;
using exam_scanner::core::QuestionStatus;
using exam_scanner::core::StudentResult;

namespace {

QuestionResult makeResult(int number, QuestionStatus status, bool isCorrect)
{
    QuestionResult result;
    result.questionNumber = number;
    result.status = status;
    result.isCorrect = isCorrect;
    return result;
}

} // namespace

EXAM_TEST_CASE(emptyStudentResultHasZeroCounts)
{
    const StudentResult result;
    EXPECT_EQ(result.totalQuestions(), 0);
    EXPECT_EQ(result.correctCount(), 0);
    EXPECT_EQ(result.uncertainCount(), 0);
    EXPECT_EQ(result.unansweredCount(), 0);
    EXPECT_EQ(result.invalidCount(), 0);
    EXPECT_TRUE(!result.isProvisional());
}

EXAM_TEST_CASE(aggregateCountsCoverEveryQuestion)
{
    StudentResult result;
    result.name = "Nguyen Van A";
    result.className = "12A1";
    result.examCode = "101";
    result.answers = {
        makeResult(1, QuestionStatus::Answered, true),
        makeResult(2, QuestionStatus::Answered, false),
        makeResult(3, QuestionStatus::Unanswered, false),
        makeResult(4, QuestionStatus::Uncertain, false),
        makeResult(5, QuestionStatus::Invalid, false),
        makeResult(6, QuestionStatus::Answered, true),
        makeResult(7, QuestionStatus::Uncertain, false),
    };

    // totalQuestions always includes unanswered, invalid and uncertain
    // questions (spec §6.1).
    EXPECT_EQ(result.totalQuestions(), 7);
    EXPECT_EQ(result.correctCount(), 2);
    EXPECT_EQ(result.uncertainCount(), 2);
    EXPECT_EQ(result.unansweredCount(), 1);
    EXPECT_EQ(result.invalidCount(), 1);
    EXPECT_TRUE(result.isProvisional());

    // Identity fields are untouched by the computation.
    EXPECT_EQ(result.name, std::string("Nguyen Van A"));
    EXPECT_EQ(result.className, std::string("12A1"));
    EXPECT_EQ(result.examCode, std::string("101"));
}

EXAM_TEST_CASE(uncertainAnswerIsNeverCountedAsCorrect)
{
    // Even if a caller marks an Uncertain answer as correct, the aggregate
    // never counts it: an uncertain answer is not confirmed (spec §6.1).
    StudentResult result;
    result.answers = {
        makeResult(1, QuestionStatus::Uncertain, true),
        makeResult(2, QuestionStatus::Answered, true),
    };

    EXPECT_EQ(result.correctCount(), 1);
    EXPECT_EQ(result.uncertainCount(), 1);
    EXPECT_EQ(result.totalQuestions(), 2);
    EXPECT_TRUE(result.isProvisional());
}

EXAM_TEST_CASE(onlyAnsweredCorrectFlagsCountAsCorrect)
{
    StudentResult result;
    result.answers = {
        makeResult(1, QuestionStatus::Answered, true),
        makeResult(2, QuestionStatus::Answered, false),
        makeResult(3, QuestionStatus::Unanswered, false),
        makeResult(4, QuestionStatus::Invalid, false),
    };

    EXPECT_EQ(result.correctCount(), 1);
    EXPECT_EQ(result.unansweredCount(), 1);
    EXPECT_EQ(result.invalidCount(), 1);
    EXPECT_EQ(result.uncertainCount(), 0);
    EXPECT_EQ(result.totalQuestions(), 4);
    EXPECT_TRUE(!result.isProvisional());
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
