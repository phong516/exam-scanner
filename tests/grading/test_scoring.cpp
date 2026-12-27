// Unit tests for scoring and student-result aggregation (spec §6.1):
// scoreQuestion, gradeStudent and StudentResult.

#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/core/result.hpp>
#include <exam_scanner/grading/grade.hpp>

#include "GradingFixtures.hpp"
#include "TestMacros.hpp"

#include <string>
#include <utility>
#include <vector>

using exam_scanner::core::AnswerKey;
using exam_scanner::core::AnswerKeyErrorCode;
using exam_scanner::core::QuestionKey;
using exam_scanner::core::QuestionResult;
using exam_scanner::core::QuestionStatus;
using exam_scanner::core::QuestionType;
using exam_scanner::core::StudentResult;
using exam_scanner::grading::GradeErrorCode;
using exam_scanner::grading::QuestionMarks;
using exam_scanner::grading::classifyQuestion;
using exam_scanner::grading::gradeStudent;
using exam_scanner::grading::scoreQuestion;
using exam_scanner::test::Circled;
using exam_scanner::test::Crossed;
using exam_scanner::test::Empty;
using exam_scanner::test::Filled;
using exam_scanner::test::Uncertain;
using exam_scanner::test::makeKey;
using exam_scanner::test::makeMarks;

namespace {

QuestionKey keyFor(int number, QuestionType type, std::vector<std::string> correct)
{
    QuestionKey key;
    key.number = number;
    key.type = type;
    key.correctAnswers = std::move(correct);
    return key;
}

} // namespace

// ---------------------------------------------------------------------------
// scoreQuestion: single choice
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(singleChoiceCorrectAnswerIsCorrect)
{
    const QuestionKey key = keyFor(1, QuestionType::SingleChoice, {"A"});
    const QuestionResult result = scoreQuestion(key, {Filled, Empty, Empty, Empty});

    EXPECT_EQ(result.questionNumber, 1);
    EXPECT_TRUE(result.type == QuestionType::SingleChoice);
    EXPECT_TRUE(result.status == QuestionStatus::Answered);
    EXPECT_EQ(result.selectedAnswers, (std::vector<std::string>{"A"}));
    EXPECT_EQ(result.correctAnswers, (std::vector<std::string>{"A"}));
    EXPECT_TRUE(result.isCorrect);
}

EXAM_TEST_CASE(singleChoiceCircledAnswerIsAnswered)
{
    const QuestionKey key = keyFor(1, QuestionType::SingleChoice, {"C"});
    const QuestionResult result = scoreQuestion(key, {Empty, Empty, Circled, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Answered);
    EXPECT_TRUE(result.isCorrect);
}

EXAM_TEST_CASE(singleChoiceWrongAnswerIsIncorrect)
{
    const QuestionKey key = keyFor(1, QuestionType::SingleChoice, {"A"});
    const QuestionResult result = scoreQuestion(key, {Empty, Circled, Empty, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Answered);
    EXPECT_EQ(result.selectedAnswers, (std::vector<std::string>{"B"}));
    EXPECT_TRUE(!result.isCorrect);
}

EXAM_TEST_CASE(unansweredQuestionIsIncorrect)
{
    const QuestionKey key = keyFor(1, QuestionType::SingleChoice, {"A"});
    const QuestionResult result = scoreQuestion(key, {Empty, Empty, Empty, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Unanswered);
    EXPECT_TRUE(result.selectedAnswers.empty());
    EXPECT_TRUE(!result.isCorrect);
}

EXAM_TEST_CASE(invalidQuestionIsIncorrect)
{
    const QuestionKey key = keyFor(1, QuestionType::SingleChoice, {"A"});
    const QuestionResult result = scoreQuestion(key, {Circled, Filled, Empty, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Invalid);
    EXPECT_EQ(result.selectedAnswers, (std::vector<std::string>{"A", "B"}));
    EXPECT_TRUE(!result.isCorrect);
}

EXAM_TEST_CASE(crossedOutCorrectAnswerIsNotCorrect)
{
    const QuestionKey key = keyFor(1, QuestionType::SingleChoice, {"A"});
    const QuestionResult result = scoreQuestion(key, {Crossed, Empty, Empty, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Unanswered);
    EXPECT_TRUE(result.selectedAnswers.empty());
    EXPECT_TRUE(!result.isCorrect);
}

EXAM_TEST_CASE(crossedOutFillOnCorrectOptionIsNotCorrect)
{
    // The student filled A and then crossed it out; a fill on another
    // option is the only thing that counts.
    const QuestionKey key = keyFor(1, QuestionType::SingleChoice, {"A"});
    const QuestionResult result = scoreQuestion(key, {Crossed, Filled, Empty, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Answered);
    EXPECT_EQ(result.selectedAnswers, (std::vector<std::string>{"B"}));
    EXPECT_TRUE(!result.isCorrect);
}

EXAM_TEST_CASE(uncertainAnswerIsNeverGuessedCorrect)
{
    const QuestionKey key = keyFor(1, QuestionType::SingleChoice, {"A"});

    // Confident selection matches the key, but another option is
    // uncertain: the question stays Uncertain and is not correct.
    const QuestionResult withMatch = scoreQuestion(key, {Filled, Uncertain, Empty, Empty});
    EXPECT_TRUE(withMatch.status == QuestionStatus::Uncertain);
    EXPECT_EQ(withMatch.selectedAnswers, (std::vector<std::string>{"A"}));
    EXPECT_TRUE(!withMatch.isCorrect);

    // The correct option itself is uncertain.
    const QuestionResult onCorrect = scoreQuestion(key, {Uncertain, Empty, Empty, Empty});
    EXPECT_TRUE(onCorrect.status == QuestionStatus::Uncertain);
    EXPECT_TRUE(onCorrect.selectedAnswers.empty());
    EXPECT_TRUE(!onCorrect.isCorrect);

    // No confident selection at all, only an uncertain one.
    const QuestionResult onlyUncertain = scoreQuestion(key, {Empty, Uncertain, Empty, Empty});
    EXPECT_TRUE(onlyUncertain.status == QuestionStatus::Uncertain);
    EXPECT_TRUE(onlyUncertain.selectedAnswers.empty());
    EXPECT_TRUE(!onlyUncertain.isCorrect);
}

// ---------------------------------------------------------------------------
// scoreQuestion: multiple choice
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(multipleChoiceExactMatchIsCorrect)
{
    const QuestionKey key = keyFor(2, QuestionType::MultipleChoice, {"A", "C"});
    const QuestionResult result = scoreQuestion(key, {Circled, Empty, Filled, Empty});

    EXPECT_TRUE(result.type == QuestionType::MultipleChoice);
    EXPECT_TRUE(result.status == QuestionStatus::Answered);
    EXPECT_EQ(result.selectedAnswers, (std::vector<std::string>{"A", "C"}));
    EXPECT_TRUE(result.isCorrect);
}

EXAM_TEST_CASE(multipleChoiceMissingCorrectOptionIsIncorrect)
{
    // Spec §6.1 has no partial credit: a missing correct option is wrong.
    const QuestionKey key = keyFor(2, QuestionType::MultipleChoice, {"A", "C"});
    const QuestionResult result = scoreQuestion(key, {Circled, Empty, Empty, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Answered);
    EXPECT_EQ(result.selectedAnswers, (std::vector<std::string>{"A"}));
    EXPECT_TRUE(!result.isCorrect);
}

EXAM_TEST_CASE(multipleChoiceExtraSelectionIsIncorrect)
{
    const QuestionKey key = keyFor(2, QuestionType::MultipleChoice, {"A", "C"});
    const QuestionResult result = scoreQuestion(key, {Circled, Filled, Filled, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Answered);
    EXPECT_EQ(result.selectedAnswers, (std::vector<std::string>{"A", "B", "C"}));
    EXPECT_TRUE(!result.isCorrect);
}

EXAM_TEST_CASE(multipleChoiceUncertainIsNeverCorrect)
{
    // All correct options are confidently selected, but another option is
    // uncertain: the question is not confirmed correct.
    const QuestionKey key = keyFor(2, QuestionType::MultipleChoice, {"A", "C"});
    const QuestionResult result = scoreQuestion(key, {Circled, Uncertain, Filled, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Uncertain);
    EXPECT_EQ(result.selectedAnswers, (std::vector<std::string>{"A", "C"}));
    EXPECT_TRUE(!result.isCorrect);
}

EXAM_TEST_CASE(keyAnswerOrderDoesNotAffectCorrectness)
{
    // QuestionKey is public: a hand-built key with unsorted answers must
    // score the same as one produced by buildQuestionKeys.
    const QuestionKey key = keyFor(1, QuestionType::MultipleChoice, {"C", "A"});
    const QuestionResult result = scoreQuestion(key, {Filled, Empty, Circled, Empty});

    EXPECT_TRUE(result.status == QuestionStatus::Answered);
    EXPECT_TRUE(result.isCorrect);
}

EXAM_TEST_CASE(scoreQuestionAcceptsPrecomputedClassification)
{
    const QuestionKey key = keyFor(3, QuestionType::SingleChoice, {"B"});
    const auto classification = classifyQuestion(key.type, {Empty, Filled, Empty, Empty});
    const QuestionResult result = scoreQuestion(key, classification);

    EXPECT_EQ(result.questionNumber, 3);
    EXPECT_TRUE(result.status == QuestionStatus::Answered);
    EXPECT_TRUE(result.isCorrect);
}

// ---------------------------------------------------------------------------
// gradeStudent: aggregation
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(gradeStudentBuildsCompleteStudentResult)
{
    // Q1 single (A)     -> correct
    // Q2 multiple (AC)  -> correct
    // Q3 single (B)     -> wrong (D selected)
    // Q4 single (D)     -> unanswered
    // Q5 single (A)     -> uncertain (confident A plus uncertain C)
    // Q6 single (C)     -> invalid (A and B selected)
    const AnswerKey key = makeKey({"A", "AC", "B", "D", "A", "C"}, 4, "101");
    const std::vector<QuestionMarks> marks = {
        makeMarks(1, {Filled, Empty, Empty, Empty}),
        makeMarks(2, {Circled, Empty, Filled, Empty}),
        makeMarks(3, {Empty, Empty, Empty, Circled}),
        makeMarks(4, {Empty, Empty, Empty, Empty}),
        makeMarks(5, {Filled, Empty, Uncertain, Empty}),
        makeMarks(6, {Circled, Filled, Empty, Empty}),
    };

    const auto graded = gradeStudent(key, "Nguyen Van A", "12A1", marks);
    EXPECT_TRUE(graded.ok());

    const StudentResult& student = graded.student;
    EXPECT_EQ(student.name, std::string("Nguyen Van A"));
    EXPECT_EQ(student.className, std::string("12A1"));
    EXPECT_EQ(student.examCode, std::string("101"));
    EXPECT_EQ(student.answers.size(), 6u);
    EXPECT_EQ(student.totalQuestions(), 6);
    EXPECT_EQ(student.correctCount(), 2);
    EXPECT_EQ(student.uncertainCount(), 1);
    EXPECT_EQ(student.unansweredCount(), 1);
    EXPECT_EQ(student.invalidCount(), 1);
    EXPECT_TRUE(student.isProvisional());

    // Per-question details are preserved in key order for display/export.
    EXPECT_EQ(student.answers[0].questionNumber, 1);
    EXPECT_TRUE(student.answers[0].isCorrect);
    EXPECT_EQ(student.answers[0].correctAnswers, (std::vector<std::string>{"A"}));

    EXPECT_EQ(student.answers[1].questionNumber, 2);
    EXPECT_TRUE(student.answers[1].type == QuestionType::MultipleChoice);
    EXPECT_TRUE(student.answers[1].isCorrect);
    EXPECT_EQ(student.answers[1].correctAnswers, (std::vector<std::string>{"A", "C"}));

    EXPECT_EQ(student.answers[2].questionNumber, 3);
    EXPECT_TRUE(student.answers[2].status == QuestionStatus::Answered);
    EXPECT_TRUE(!student.answers[2].isCorrect);
    EXPECT_EQ(student.answers[2].selectedAnswers, (std::vector<std::string>{"D"}));
    EXPECT_EQ(student.answers[2].correctAnswers, (std::vector<std::string>{"B"}));

    EXPECT_EQ(student.answers[3].questionNumber, 4);
    EXPECT_TRUE(student.answers[3].status == QuestionStatus::Unanswered);
    EXPECT_TRUE(student.answers[3].selectedAnswers.empty());
    EXPECT_TRUE(!student.answers[3].isCorrect);

    EXPECT_EQ(student.answers[4].questionNumber, 5);
    EXPECT_TRUE(student.answers[4].status == QuestionStatus::Uncertain);
    EXPECT_EQ(student.answers[4].selectedAnswers, (std::vector<std::string>{"A"}));
    EXPECT_TRUE(!student.answers[4].isCorrect);

    EXPECT_EQ(student.answers[5].questionNumber, 6);
    EXPECT_TRUE(student.answers[5].status == QuestionStatus::Invalid);
    EXPECT_EQ(student.answers[5].selectedAnswers, (std::vector<std::string>{"A", "B"}));
    EXPECT_TRUE(!student.answers[5].isCorrect);
}

EXAM_TEST_CASE(perfectScoreIsNotProvisional)
{
    const AnswerKey key = makeKey({"A", "B"}, 4, "102");
    const auto graded = gradeStudent(key, "Tran Thi B", "12A2",
                                     {makeMarks(1, {Circled, Empty, Empty, Empty}),
                                      makeMarks(2, {Empty, Filled, Empty, Empty})});

    EXPECT_TRUE(graded.ok());
    EXPECT_EQ(graded.student.examCode, std::string("102"));
    EXPECT_EQ(graded.student.totalQuestions(), 2);
    EXPECT_EQ(graded.student.correctCount(), 2);
    EXPECT_EQ(graded.student.uncertainCount(), 0);
    EXPECT_EQ(graded.student.unansweredCount(), 0);
    EXPECT_EQ(graded.student.invalidCount(), 0);
    EXPECT_TRUE(!graded.student.isProvisional());
}

EXAM_TEST_CASE(totalQuestionsIncludesBlankInvalidAndUncertainQuestions)
{
    const AnswerKey key = makeKey({"A", "B", "C", "D"}, 4);
    const auto graded = gradeStudent(key, "Pham D", "12A1", {
        makeMarks(1, {Empty, Empty, Empty, Empty}),     // unanswered
        makeMarks(2, {Uncertain, Empty, Empty, Empty}), // uncertain
        makeMarks(3, {Circled, Filled, Empty, Empty}),  // invalid
        makeMarks(4, {Empty, Empty, Empty, Circled}),   // correct
    });

    EXPECT_TRUE(graded.ok());
    EXPECT_EQ(graded.student.totalQuestions(), 4);
    EXPECT_EQ(graded.student.correctCount(), 1);
    EXPECT_EQ(graded.student.unansweredCount(), 1);
    EXPECT_EQ(graded.student.uncertainCount(), 1);
    EXPECT_EQ(graded.student.invalidCount(), 1);
    EXPECT_TRUE(graded.student.isProvisional());
}

EXAM_TEST_CASE(marksMayArriveInAnyOrder)
{
    const AnswerKey key = makeKey({"A", "B", "C"}, 4);
    const auto graded = gradeStudent(key, "Le Van C", "12A1", {
        makeMarks(3, {Empty, Empty, Filled, Empty}),
        makeMarks(1, {Filled, Empty, Empty, Empty}),
        makeMarks(2, {Empty, Circled, Empty, Empty}),
    });

    EXPECT_TRUE(graded.ok());
    EXPECT_EQ(graded.student.answers.size(), 3u);
    EXPECT_EQ(graded.student.answers[0].questionNumber, 1);
    EXPECT_EQ(graded.student.answers[1].questionNumber, 2);
    EXPECT_EQ(graded.student.answers[2].questionNumber, 3);
    EXPECT_EQ(graded.student.correctCount(), 3);
}

// ---------------------------------------------------------------------------
// gradeStudent: expected failures
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(gradeStudentRejectsInvalidAnswerKey)
{
    // Q2 has no correct answer, so the key is invalid.
    const AnswerKey key = makeKey({"A", ""}, 4, "101");
    const auto graded = gradeStudent(key, "Nguyen Van A", "12A1", {
        makeMarks(1, {Filled, Empty, Empty, Empty}),
        makeMarks(2, {Filled, Empty, Empty, Empty}),
    });

    EXPECT_TRUE(!graded.ok());
    EXPECT_TRUE(graded.error.code == GradeErrorCode::InvalidAnswerKey);
    EXPECT_EQ(graded.error.questionNumber, 2);
    EXPECT_TRUE(graded.error.keyError.code == AnswerKeyErrorCode::EmptyCorrectAnswers);
    EXPECT_TRUE(!graded.error.message.empty());
    EXPECT_EQ(graded.student.totalQuestions(), 0);
    EXPECT_TRUE(graded.student.answers.empty());
}

EXAM_TEST_CASE(gradeStudentRejectsEmptyExamCode)
{
    const AnswerKey key = makeKey({"A"}, 4, "");
    const auto graded = gradeStudent(key, "Nguyen Van A", "12A1",
                                     {makeMarks(1, {Filled, Empty, Empty, Empty})});

    EXPECT_TRUE(!graded.ok());
    EXPECT_TRUE(graded.error.code == GradeErrorCode::InvalidAnswerKey);
    EXPECT_EQ(graded.error.questionNumber, 0);
    EXPECT_TRUE(graded.error.keyError.code == AnswerKeyErrorCode::EmptyExamCode);
    EXPECT_TRUE(graded.student.answers.empty());
}

EXAM_TEST_CASE(gradeStudentRejectsMissingQuestionMarks)
{
    const AnswerKey key = makeKey({"A", "B", "C"}, 4);
    const auto graded = gradeStudent(key, "Nguyen Van A", "12A1", {
        makeMarks(1, {Filled, Empty, Empty, Empty}),
        makeMarks(3, {Filled, Empty, Empty, Empty}),
    });

    EXPECT_TRUE(!graded.ok());
    EXPECT_TRUE(graded.error.code == GradeErrorCode::MissingQuestionMarks);
    EXPECT_EQ(graded.error.questionNumber, 2);
    EXPECT_TRUE(!graded.error.message.empty());
    EXPECT_EQ(graded.student.totalQuestions(), 0);
    EXPECT_TRUE(graded.student.answers.empty());
}

EXAM_TEST_CASE(gradeStudentRejectsDuplicateQuestionMarks)
{
    const AnswerKey key = makeKey({"A", "B"}, 4);
    const auto graded = gradeStudent(key, "Nguyen Van A", "12A1", {
        makeMarks(1, {Filled, Empty, Empty, Empty}),
        makeMarks(1, {Empty, Filled, Empty, Empty}),
        makeMarks(2, {Empty, Filled, Empty, Empty}),
    });

    EXPECT_TRUE(!graded.ok());
    EXPECT_TRUE(graded.error.code == GradeErrorCode::DuplicateQuestionMarks);
    EXPECT_EQ(graded.error.questionNumber, 1);
    EXPECT_TRUE(graded.student.answers.empty());
}

EXAM_TEST_CASE(gradeStudentRejectsUnexpectedQuestionMarks)
{
    const AnswerKey key = makeKey({"A", "B"}, 4);
    const auto graded = gradeStudent(key, "Nguyen Van A", "12A1", {
        makeMarks(1, {Filled, Empty, Empty, Empty}),
        makeMarks(2, {Empty, Filled, Empty, Empty}),
        makeMarks(9, {Empty, Empty, Filled, Empty}),
    });

    EXPECT_TRUE(!graded.ok());
    EXPECT_TRUE(graded.error.code == GradeErrorCode::UnexpectedQuestionMarks);
    EXPECT_EQ(graded.error.questionNumber, 9);
    EXPECT_TRUE(graded.student.answers.empty());
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
