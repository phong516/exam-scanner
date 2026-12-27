// Unit tests for answer-key validation and normalization.
//
// Covered spec rules: §3.1 (question-type derivation), plus the
// expected-failure paths of core::validateAnswerKey and
// core::buildQuestionKeys.

#include <exam_scanner/core/answer_key.hpp>

#include "DomainFixtures.hpp"
#include "TestMacros.hpp"

#include <string>
#include <vector>

using exam_scanner::core::AnswerKey;
using exam_scanner::core::AnswerKeyErrorCode;
using exam_scanner::core::QuestionType;
using exam_scanner::core::buildQuestionKeys;
using exam_scanner::core::validateAnswerKey;
using exam_scanner::test::makeKey;

EXAM_TEST_CASE(validKeyValidatesAndBuildsNormalizedQuestions)
{
    const AnswerKey key = makeKey({"A", "AC"}, 4, "101");

    EXPECT_TRUE(validateAnswerKey(key).ok());

    const auto built = buildQuestionKeys(key);
    EXPECT_TRUE(built.ok());
    EXPECT_EQ(built.questions.size(), 2u);

    EXPECT_EQ(built.questions[0].number, 1);
    EXPECT_TRUE(built.questions[0].type == QuestionType::SingleChoice);
    EXPECT_EQ(built.questions[0].correctAnswers, (std::vector<std::string>{"A"}));

    EXPECT_EQ(built.questions[1].number, 2);
    EXPECT_TRUE(built.questions[1].type == QuestionType::MultipleChoice);
    EXPECT_EQ(built.questions[1].correctAnswers, (std::vector<std::string>{"A", "C"}));
}

EXAM_TEST_CASE(questionTypeIsDerivedFromCorrectAnswerCount)
{
    // Spec §3.1: exactly one correct answer -> SingleChoice,
    // more than one -> MultipleChoice.
    const auto built = buildQuestionKeys(makeKey({"A", "BD", "ABC"}));
    EXPECT_TRUE(built.ok());
    EXPECT_TRUE(built.questions[0].type == QuestionType::SingleChoice);
    EXPECT_TRUE(built.questions[1].type == QuestionType::MultipleChoice);
    EXPECT_TRUE(built.questions[2].type == QuestionType::MultipleChoice);

    EXPECT_EQ(built.questions[1].correctAnswers, (std::vector<std::string>{"B", "D"}));
    EXPECT_EQ(built.questions[2].correctAnswers, (std::vector<std::string>{"A", "B", "C"}));
}

EXAM_TEST_CASE(answerLettersAreTrimmedUpperCasedSortedAndDeduplicated)
{
    AnswerKey key = makeKey({"", ""}, 4);
    key.entries[0].correctAnswers = {" b "};
    key.entries[1].correctAnswers = {"D", "a", "C"};

    const auto built = buildQuestionKeys(key);
    EXPECT_TRUE(built.ok());
    EXPECT_EQ(built.questions.size(), 2u);
    EXPECT_EQ(built.questions[0].correctAnswers, (std::vector<std::string>{"B"}));
    EXPECT_EQ(built.questions[1].correctAnswers, (std::vector<std::string>{"A", "C", "D"}));
    EXPECT_TRUE(built.questions[1].type == QuestionType::MultipleChoice);
}

EXAM_TEST_CASE(emptyExamCodeIsRejected)
{
    AnswerKey key = makeKey({"A"}, 4, "");
    auto error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::EmptyExamCode);
    EXPECT_EQ(error.questionNumber, 0);
    EXPECT_TRUE(!error.message.empty());

    key.examCode = "   \t ";
    error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::EmptyExamCode);

    const auto built = buildQuestionKeys(key);
    EXPECT_TRUE(!built.ok());
    EXPECT_TRUE(built.error.code == AnswerKeyErrorCode::EmptyExamCode);
    EXPECT_TRUE(built.questions.empty());
}

EXAM_TEST_CASE(keyWithoutQuestionsIsRejected)
{
    AnswerKey key;
    key.examCode = "101";

    const auto error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::NoQuestions);
    EXPECT_EQ(error.questionNumber, 0);
}

EXAM_TEST_CASE(optionCountMustBeZeroOrAPlausibleOptionNumber)
{
    // 0 means "not specified".
    EXPECT_TRUE(validateAnswerKey(makeKey({"A"}, 0)).ok());
    EXPECT_TRUE(validateAnswerKey(makeKey({"A"}, 4)).ok());
    EXPECT_TRUE(validateAnswerKey(makeKey({"Z"}, 26)).ok());

    auto error = validateAnswerKey(makeKey({"A"}, -1));
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::InvalidOptionCount);
    EXPECT_EQ(error.questionNumber, 0);

    error = validateAnswerKey(makeKey({"A"}, 27));
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::InvalidOptionCount);
    EXPECT_EQ(error.questionNumber, 0);
}

EXAM_TEST_CASE(questionNumbersMustBePositive)
{
    AnswerKey key = makeKey({"A", "B"}, 4);

    key.entries[0].number = 0;
    auto error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::InvalidQuestionNumber);
    EXPECT_EQ(error.questionNumber, 0);

    key.entries[0].number = -3;
    error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::InvalidQuestionNumber);
    EXPECT_EQ(error.questionNumber, -3);
}

EXAM_TEST_CASE(duplicateQuestionNumberIsRejected)
{
    AnswerKey key = makeKey({"A", "B"}, 4);
    key.entries[1].number = 1;

    const auto error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::DuplicateQuestionNumber);
    EXPECT_EQ(error.questionNumber, 1);
}

EXAM_TEST_CASE(nonContiguousQuestionNumbersAreRejected)
{
    // Gap: 1, 3.
    AnswerKey key = makeKey({"A", "B"}, 4);
    key.entries[1].number = 3;
    auto error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::NonContiguousQuestionNumbers);
    EXPECT_EQ(error.questionNumber, 3);

    // Missing first question: 2, 3.
    key.entries[0].number = 2;
    key.entries[1].number = 3;
    error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::NonContiguousQuestionNumbers);
    EXPECT_EQ(error.questionNumber, 2);

    // Out of order: 2, 1.
    key.entries[0].number = 2;
    key.entries[1].number = 1;
    error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::NonContiguousQuestionNumbers);
    EXPECT_EQ(error.questionNumber, 2);
}

EXAM_TEST_CASE(questionWithoutCorrectAnswersIsRejected)
{
    const AnswerKey key = makeKey({"A", ""}, 4);

    const auto error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::EmptyCorrectAnswers);
    EXPECT_EQ(error.questionNumber, 2);

    const auto built = buildQuestionKeys(key);
    EXPECT_TRUE(!built.ok());
    EXPECT_TRUE(built.questions.empty());
}

EXAM_TEST_CASE(correctAnswersMustBeSingleLetters)
{
    const auto expectInvalid = [](std::vector<std::string> answers) {
        AnswerKey key = makeKey({"A"}, 0);
        key.entries[0].correctAnswers = std::move(answers);
        const auto error = validateAnswerKey(key);
        EXPECT_TRUE(error.code == AnswerKeyErrorCode::InvalidAnswerOption);
        EXPECT_EQ(error.questionNumber, 1);
    };

    expectInvalid({"AB"});     // two letters
    expectInvalid({""});       // empty answer
    expectInvalid({"   "});    // blank answer
    expectInvalid({"1"});      // digit
    expectInvalid({"A1"});     // letter plus digit
    expectInvalid({"\xC3\x84"}); // non-ASCII letter
}

EXAM_TEST_CASE(correctAnswersMustBeWithinOptionCountWhenGiven)
{
    // optionCount 4 -> A..D.
    auto error = validateAnswerKey(makeKey({"E"}, 4));
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::AnswerOptionOutOfRange);
    EXPECT_EQ(error.questionNumber, 1);

    EXPECT_TRUE(validateAnswerKey(makeKey({"D"}, 4)).ok());

    // optionCount 0 means unknown: any letter A..Z is accepted.
    EXPECT_TRUE(validateAnswerKey(makeKey({"E"}, 0)).ok());
}

EXAM_TEST_CASE(duplicateCorrectAnswerIsRejected)
{
    AnswerKey key = makeKey({"A"}, 4);
    key.entries[0].correctAnswers = {"A", "a"};

    const auto error = validateAnswerKey(key);
    EXPECT_TRUE(error.code == AnswerKeyErrorCode::DuplicateCorrectAnswer);
    EXPECT_EQ(error.questionNumber, 1);
}

EXAM_TEST_CASE(buildQuestionKeysReportsTheSameErrorsAsValidateAnswerKey)
{
    std::vector<AnswerKey> invalidKeys;
    invalidKeys.push_back(makeKey({"A"}, 4, "")); // empty exam code
    invalidKeys.push_back(makeKey({"A"}, -1));    // bad option count
    invalidKeys.push_back(makeKey({"", "B"}));    // empty correct answers
    {
        // One raw answer "AB" (two letters in a single string) — unlike
        // makeKey({"AB"}), which means two separate answers A and B.
        AnswerKey notSingleLetter = makeKey({"A"});
        notSingleLetter.entries[0].correctAnswers = {"AB"};
        invalidKeys.push_back(notSingleLetter);
    }
    invalidKeys.push_back(makeKey({"E"}, 4));     // out of range

    {
        AnswerKey noQuestions;
        noQuestions.examCode = "101";
        invalidKeys.push_back(noQuestions);
    }
    {
        AnswerKey duplicateNumber = makeKey({"A", "B"});
        duplicateNumber.entries[1].number = 1;
        invalidKeys.push_back(duplicateNumber);
    }
    {
        AnswerKey duplicateLetter = makeKey({"A"});
        duplicateLetter.entries[0].correctAnswers = {"A", "B", "a"};
        invalidKeys.push_back(duplicateLetter);
    }

    for (const AnswerKey& key : invalidKeys) {
        const auto error = validateAnswerKey(key);
        EXPECT_TRUE(!error.ok());
        EXPECT_TRUE(!error.message.empty());

        const auto built = buildQuestionKeys(key);
        EXPECT_TRUE(!built.ok());
        EXPECT_TRUE(built.error.code == error.code);
        EXPECT_EQ(built.error.questionNumber, error.questionNumber);
        EXPECT_TRUE(built.questions.empty());
    }
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
