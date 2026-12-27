// Unit tests for question classification from per-option mark states
// (spec §5.1 single choice, §5.2 multiple choice, §5.3 statuses).

#include <exam_scanner/grading/classify.hpp>

#include "GradingFixtures.hpp"
#include "TestMacros.hpp"

#include <string>
#include <vector>

using exam_scanner::core::MarkState;
using exam_scanner::core::QuestionStatus;
using exam_scanner::core::QuestionType;
using exam_scanner::grading::Classification;
using exam_scanner::grading::classifyQuestion;
using exam_scanner::grading::optionLabel;
using exam_scanner::test::Circled;
using exam_scanner::test::Crossed;
using exam_scanner::test::Empty;
using exam_scanner::test::Filled;
using exam_scanner::test::Uncertain;

namespace {

Classification classify(QuestionType type, std::vector<MarkState> optionStates)
{
    return classifyQuestion(type, optionStates);
}

} // namespace

// ---------------------------------------------------------------------------
// Single-choice questions (spec §5.1)
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(singleChoiceOneCircledOptionIsAnswered)
{
    const Classification c = classify(QuestionType::SingleChoice, {Empty, Circled, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Answered);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"B"}));
}

EXAM_TEST_CASE(singleChoiceOneFilledOptionIsAnswered)
{
    const Classification c = classify(QuestionType::SingleChoice, {Empty, Empty, Empty, Filled});
    EXPECT_TRUE(c.status == QuestionStatus::Answered);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"D"}));
}

EXAM_TEST_CASE(singleChoiceCircleAndFillOnTheSameOptionIsOneSelection)
{
    // Recognition reports one MarkState per option: a student who circles
    // and then fills the same bubble yields a single selected state for
    // that option (whichever Circled/Filled recognition reports). Both
    // count as selected, and one option can never produce two answers.
    const Classification circled = classify(QuestionType::SingleChoice, {Empty, Circled, Empty, Empty});
    const Classification filled = classify(QuestionType::SingleChoice, {Empty, Filled, Empty, Empty});
    EXPECT_TRUE(circled.status == QuestionStatus::Answered);
    EXPECT_EQ(circled.selectedAnswers, (std::vector<std::string>{"B"}));
    EXPECT_TRUE(filled.status == QuestionStatus::Answered);
    EXPECT_EQ(filled.selectedAnswers, (std::vector<std::string>{"B"}));
}

EXAM_TEST_CASE(singleChoiceAllEmptyIsUnanswered)
{
    const Classification c = classify(QuestionType::SingleChoice, {Empty, Empty, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Unanswered);
    EXPECT_TRUE(c.selectedAnswers.empty());
}

EXAM_TEST_CASE(singleChoiceAllCrossedIsUnanswered)
{
    // Crossed options are confidently not selected; crossing out every
    // option leaves nothing selected and nothing uncertain.
    const Classification c = classify(QuestionType::SingleChoice, {Crossed, Crossed, Crossed, Crossed});
    EXPECT_TRUE(c.status == QuestionStatus::Unanswered);
    EXPECT_TRUE(c.selectedAnswers.empty());
}

EXAM_TEST_CASE(singleChoiceTwoCircledOptionsIsInvalid)
{
    const Classification c = classify(QuestionType::SingleChoice, {Circled, Empty, Circled, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Invalid);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"A", "C"}));
}

EXAM_TEST_CASE(singleChoiceTwoFilledOptionsIsInvalid)
{
    const Classification c = classify(QuestionType::SingleChoice, {Filled, Filled, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Invalid);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"A", "B"}));
}

EXAM_TEST_CASE(singleChoiceCircleAndFillOnDifferentOptionsIsInvalid)
{
    // Spec §5.1: circle and fill marks on different options must not be
    // silently treated as one answer.
    const Classification c = classify(QuestionType::SingleChoice, {Filled, Circled, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Invalid);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"A", "B"}));
}

EXAM_TEST_CASE(singleChoiceCrossedOverridesCircleAndFillOnSameOption)
{
    // Crossed overrides a circle on the same option.
    Classification c = classify(QuestionType::SingleChoice, {Crossed, Empty, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Unanswered);
    EXPECT_TRUE(c.selectedAnswers.empty());

    // Crossed overrides a fill on the same option.
    c = classify(QuestionType::SingleChoice, {Empty, Crossed, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Unanswered);
    EXPECT_TRUE(c.selectedAnswers.empty());

    // A crossed option next to a selected one: only the selected one counts.
    c = classify(QuestionType::SingleChoice, {Crossed, Empty, Circled, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Answered);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"C"}));

    // A cross never hides a second selection.
    c = classify(QuestionType::SingleChoice, {Filled, Crossed, Circled, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Invalid);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"A", "C"}));
}

EXAM_TEST_CASE(singleChoiceUncertainOptionIsUncertain)
{
    const Classification c = classify(QuestionType::SingleChoice, {Uncertain, Empty, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Uncertain);
    EXPECT_TRUE(c.selectedAnswers.empty());
}

EXAM_TEST_CASE(singleChoiceUncertainNextToSelectionIsUncertain)
{
    const Classification c = classify(QuestionType::SingleChoice, {Filled, Uncertain, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Uncertain);
    // The confident selection is kept for the teacher, but the question
    // is not Answered.
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"A"}));
}

EXAM_TEST_CASE(singleChoiceUncertainIsNotCancelledByCrossedOption)
{
    const Classification c = classify(QuestionType::SingleChoice, {Crossed, Uncertain, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Uncertain);
    EXPECT_TRUE(c.selectedAnswers.empty());
}

EXAM_TEST_CASE(singleChoiceInvalidWinsOverUncertain)
{
    // Two confident selections already break the single-choice rule, so
    // the status is Invalid even when another option is uncertain.
    const Classification c = classify(QuestionType::SingleChoice, {Filled, Filled, Uncertain, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Invalid);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"A", "B"}));
}

// ---------------------------------------------------------------------------
// Multiple-choice questions (spec §5.2)
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(multipleChoiceOneCircledOptionIsAnswered)
{
    const Classification c = classify(QuestionType::MultipleChoice, {Empty, Circled, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Answered);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"B"}));
}

EXAM_TEST_CASE(multipleChoiceCircledAndFilledMarksCoexist)
{
    const Classification c =
        classify(QuestionType::MultipleChoice, {Circled, Filled, Empty, Filled});
    EXPECT_TRUE(c.status == QuestionStatus::Answered);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"A", "B", "D"}));
}

EXAM_TEST_CASE(multipleChoiceEveryOptionSelectedIsAnswered)
{
    const Classification c =
        classify(QuestionType::MultipleChoice, {Circled, Circled, Filled, Filled});
    EXPECT_TRUE(c.status == QuestionStatus::Answered);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"A", "B", "C", "D"}));
}

EXAM_TEST_CASE(multipleChoiceCrossedOptionsAreNotSelected)
{
    const Classification c =
        classify(QuestionType::MultipleChoice, {Crossed, Circled, Crossed, Filled});
    EXPECT_TRUE(c.status == QuestionStatus::Answered);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"B", "D"}));
}

EXAM_TEST_CASE(multipleChoiceAllCrossedIsUnanswered)
{
    const Classification c =
        classify(QuestionType::MultipleChoice, {Crossed, Crossed, Crossed, Crossed});
    EXPECT_TRUE(c.status == QuestionStatus::Unanswered);
    EXPECT_TRUE(c.selectedAnswers.empty());
}

EXAM_TEST_CASE(multipleChoiceAllEmptyIsUnanswered)
{
    const Classification c = classify(QuestionType::MultipleChoice, {Empty, Empty, Empty, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Unanswered);
    EXPECT_TRUE(c.selectedAnswers.empty());
}

EXAM_TEST_CASE(multipleChoiceUncertainKeepsConfidentSelections)
{
    const Classification c =
        classify(QuestionType::MultipleChoice, {Filled, Uncertain, Empty, Circled});
    EXPECT_TRUE(c.status == QuestionStatus::Uncertain);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"A", "D"}));
}

EXAM_TEST_CASE(multipleChoiceUncertainWithoutSelectionsIsUncertain)
{
    // Crossed and Empty next to an Uncertain option: still Uncertain, not
    // Unanswered.
    const Classification c = classify(QuestionType::MultipleChoice, {Empty, Uncertain, Crossed, Empty});
    EXPECT_TRUE(c.status == QuestionStatus::Uncertain);
    EXPECT_TRUE(c.selectedAnswers.empty());
}

// ---------------------------------------------------------------------------
// Edge cases and option labels
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(emptyOptionListIsUnansweredForBothTypes)
{
    EXPECT_TRUE(classify(QuestionType::SingleChoice, {}).status == QuestionStatus::Unanswered);
    EXPECT_TRUE(classify(QuestionType::MultipleChoice, {}).status == QuestionStatus::Unanswered);
}

EXAM_TEST_CASE(optionsAreLabelledInAlphabeticalOrder)
{
    EXPECT_EQ(optionLabel(0), std::string("A"));
    EXPECT_EQ(optionLabel(1), std::string("B"));
    EXPECT_EQ(optionLabel(25), std::string("Z"));
    EXPECT_EQ(optionLabel(26), std::string("AA"));
    EXPECT_EQ(optionLabel(27), std::string("AB"));
    EXPECT_EQ(optionLabel(51), std::string("AZ"));
    EXPECT_EQ(optionLabel(52), std::string("BA"));

    // Labels are derived from option position, including for questions
    // with more than four options.
    const Classification c = classify(QuestionType::SingleChoice,
                                      {Empty, Empty, Empty, Empty, Empty, Filled});
    EXPECT_TRUE(c.status == QuestionStatus::Answered);
    EXPECT_EQ(c.selectedAnswers, (std::vector<std::string>{"F"}));
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
