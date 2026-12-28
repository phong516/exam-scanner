// Unit tests for colored-ink student-circle detection (M8 E4 synthetic
// phase): decides which option letter of each question the student circled,
// separating blue/purple pen ink from black print by channel spread and
// keeping ambiguous marks Uncertain (the project's never-guess rule).
//
// Model-free: pages are generated in code with a deterministic seeded LCG
// (ExamCircleTestSupport.hpp; no image fixtures, no rand()/time).

#include <exam_scanner/recognition/exam_circle_detector.hpp>
#include <exam_scanner/recognition/exam_layout.hpp>

#include "ExamCircleTestSupport.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

using exam_scanner::recognition::CircledState;
using exam_scanner::recognition::detectCircledAnswers;
using exam_scanner::recognition::ExamCircleError;
using exam_scanner::recognition::ExamCircleErrorCode;
using exam_scanner::recognition::ExamCircleResult;
using exam_scanner::recognition::ExamLayout;
using exam_scanner::recognition::ExamOptionCircle;
using exam_scanner::recognition::ExamOptionLayout;
using exam_scanner::recognition::ExamQuestionCircles;
using exam_scanner::recognition::ExamQuestionLayout;
using exam_scanner::recognition::kCircleRingCoverageMin;

using exam_scanner::test::CircleTestLcg;
using exam_scanner::test::drawOptionLabel;
using exam_scanner::test::drawWobblyArc;
using exam_scanner::test::drawWobblyCircle;
using exam_scanner::test::kBluePenBgr;
using exam_scanner::test::kExamPageHeight;
using exam_scanner::test::kExamPageWidth;
using exam_scanner::test::kLowSpreadPenBgr;
using exam_scanner::test::kPurplePenBgr;

namespace {

constexpr double kTwoPi = 6.28318530717958647692;

const char* stateName(CircledState state)
{
    switch (state) {
    case CircledState::NotCircled:
        return "NotCircled";
    case CircledState::Circled:
        return "Circled";
    case CircledState::Uncertain:
        return "Uncertain";
    }
    return "?";
}

/// Synthetic exam page: white BGR canvas plus option labels drawn with
/// cv::putText. Option boxes recorded in the layout are the exact measured
/// text boxes that were drawn into (and the same rects the layout gets).
class SyntheticExam {
public:
    explicit SyntheticExam(int width = kExamPageWidth, int height = kExamPageHeight)
        : page_(height, width, CV_8UC3, cv::Scalar(255, 255, 255))
    {
    }

    cv::Mat& image() { return page_; }
    ExamLayout& layout() { return layout_; }
    const ExamLayout& layout() const { return layout_; }

    /// Draws a complete question: four option labels "A.".."D." in a 2x2
    /// grid with wide spacing (rings around one option never reach another).
    /// The first option row starts at topY.
    ExamQuestionLayout& addCompleteQuestion(int number, int topY)
    {
        ExamQuestionLayout question;
        question.number = number;
        question.box = cv::Rect(page_.cols / 10, topY, 200, 40);
        const char letters[] = {'A', 'B', 'C', 'D'};
        const int columns[] = {page_.cols / 8, page_.cols / 2, page_.cols / 8, page_.cols / 2};
        const int rows[] = {topY + 100, topY + 100, topY + 320, topY + 320};
        for (int index = 0; index < 4; ++index) {
            ExamOptionLayout option;
            option.letter = letters[index];
            option.box = drawOptionLabel(page_, columns[index], rows[index], letters[index]);
            option.text = std::string(1, letters[index]) + ". option";
            question.options.push_back(option);
        }
        layout_.questions.push_back(question);
        return layout_.questions.back();
    }

    /// Adds a question with explicit option boxes (for the trailing question).
    ExamQuestionLayout& addPartialQuestion(int number, int topY, int optionCount)
    {
        ExamQuestionLayout question;
        question.number = number;
        question.box = cv::Rect(page_.cols / 10, topY, 200, 40);
        const char letters[] = {'A', 'B', 'C', 'D'};
        const int columns[] = {page_.cols / 8, page_.cols / 2, page_.cols / 8, page_.cols / 2};
        const int rows[] = {topY + 100, topY + 100, topY + 320, topY + 320};
        for (int index = 0; index < optionCount; ++index) {
            ExamOptionLayout option;
            option.letter = letters[index];
            option.box = drawOptionLabel(page_, columns[index], rows[index], letters[index]);
            option.text = std::string(1, letters[index]) + ". option";
            question.options.push_back(option);
        }
        layout_.questions.push_back(question);
        return layout_.questions.back();
    }

private:
    cv::Mat page_;
    ExamLayout layout_;
};

/// Where the fake circle wraps around an option box: centre = box centre,
/// rx/ry = factor * box half extents.
cv::Point2d boxCenter(const cv::Rect& box)
{
    return cv::Point2d(static_cast<double>(box.x) + static_cast<double>(box.width) * 0.5,
                       static_cast<double>(box.y) + static_cast<double>(box.height) * 0.5);
}

void circleAroundBox(cv::Mat& page, const cv::Rect& box, double factor,
                     const cv::Scalar& colorBgr, std::uint64_t seed)
{
    const cv::Point2d center = boxCenter(box);
    drawWobblyCircle(page, center.x, center.y, factor * static_cast<double>(box.width) * 0.5,
                     factor * static_cast<double>(box.height) * 0.5, colorBgr, seed);
}

void expectOptionStates(const ExamCircleResult& result, std::size_t questionIndex,
                        const std::vector<CircledState>& expected, const char* label)
{
    if (questionIndex >= result.questions.size()) {
        std::fprintf(stderr, "%s: missing question index %zu (have %zu)\n", label,
                     questionIndex, result.questions.size());
        EXPECT_TRUE(questionIndex < result.questions.size());
        return;
    }
    const ExamQuestionCircles& question = result.questions[questionIndex];
    bool matches = question.options.size() == expected.size();
    for (std::size_t index = 0; matches && index < expected.size(); ++index) {
        matches = question.options[index].state == expected[index];
    }
    if (!matches) {
        std::fprintf(stderr, "%s: question %d states mismatch:", label, question.number);
        for (const ExamOptionCircle& option : question.options) {
            std::fprintf(stderr, " %c=%s(%.3f)", option.letter, stateName(option.state),
                         option.ringCoverage);
        }
        std::fprintf(stderr, "\n");
    }
    EXPECT_TRUE(matches);
}

bool hasUncertainQuestion(const ExamCircleResult& result, int number)
{
    for (int uncertain : result.uncertainQuestions) {
        if (uncertain == number) {
            return true;
        }
    }
    return false;
}

} // namespace

// 1. Errors: bad page images -> BadInputImage; unusable layouts -> BadLayout.
EXAM_TEST_CASE(rejectsBadInputAndBadLayout)
{
    SyntheticExam validPage;
    validPage.addCompleteQuestion(1, 100);
    const ExamLayout validLayout = validPage.layout();

    // Empty image.
    {
        const cv::Mat empty;
        ExamCircleError error;
        const ExamCircleResult result = detectCircledAnswers(empty, validLayout, error);
        EXPECT_TRUE(!error.ok());
        EXPECT_TRUE(error.code == ExamCircleErrorCode::BadInputImage);
        EXPECT_TRUE(!error.message.empty());
        EXPECT_TRUE(!result.ok());
        EXPECT_TRUE(result.error.code == ExamCircleErrorCode::BadInputImage);
        EXPECT_TRUE(result.questions.empty());
        EXPECT_TRUE(result.uncertainQuestions.empty());
    }
    // 32-bit float image.
    {
        const cv::Mat floatPage(100, 100, CV_32FC3, cv::Scalar(255, 255, 255));
        ExamCircleError error;
        const ExamCircleResult result = detectCircledAnswers(floatPage, validLayout, error);
        EXPECT_TRUE(error.code == ExamCircleErrorCode::BadInputImage);
        EXPECT_TRUE(result.questions.empty());
    }
    // Grayscale page: color is required for student-ink separation.
    {
        const cv::Mat gray(validPage.image().rows, validPage.image().cols, CV_8UC1,
                           cv::Scalar(255));
        ExamCircleError error;
        const ExamCircleResult result = detectCircledAnswers(gray, validLayout, error);
        EXPECT_TRUE(error.code == ExamCircleErrorCode::BadInputImage);
        EXPECT_TRUE(result.questions.empty());
    }

    // Empty layout (no questions, no trailing question).
    {
        ExamCircleError error;
        const ExamCircleResult result =
            detectCircledAnswers(validPage.image(), ExamLayout{}, error);
        EXPECT_TRUE(!error.ok());
        EXPECT_TRUE(error.code == ExamCircleErrorCode::BadLayout);
        EXPECT_TRUE(!error.message.empty());
        EXPECT_TRUE(result.questions.empty());
    }
    // An option box outside the page.
    {
        ExamLayout layout = validLayout;
        layout.questions[0].options[2].box =
            cv::Rect(validPage.image().cols - 5, 120, 60, 45);
        ExamCircleError error;
        const ExamCircleResult result =
            detectCircledAnswers(validPage.image(), layout, error);
        EXPECT_TRUE(error.code == ExamCircleErrorCode::BadLayout);
        EXPECT_TRUE(result.questions.empty());
    }
    // The trailing question's option boxes are validated too.
    {
        ExamLayout layout = validLayout;
        layout.hasTrailingQuestion = true;
        layout.trailing.number = 2;
        ExamOptionLayout offPage;
        offPage.letter = 'A';
        offPage.box = cv::Rect(10, validPage.image().rows - 3, 50, 45);
        layout.trailing.options.push_back(offPage);
        ExamCircleError error;
        const ExamCircleResult result =
            detectCircledAnswers(validPage.image(), layout, error);
        EXPECT_TRUE(error.code == ExamCircleErrorCode::BadLayout);
    }
    // A layout whose only question is the trailing marker is valid.
    {
        ExamLayout layout;
        layout.hasTrailingQuestion = true;
        layout.trailing.number = 9;
        layout.trailing.box = cv::Rect(80, 60, 200, 40);
        ExamOptionLayout optionA;
        optionA.letter = 'A';
        optionA.box = drawOptionLabel(validPage.image(), 100, 100, 'A');
        layout.trailing.options.push_back(optionA);
        ExamCircleError error;
        const ExamCircleResult result =
            detectCircledAnswers(validPage.image(), layout, error);
        EXPECT_TRUE(error.ok());
        EXPECT_TRUE(result.ok());
        EXPECT_TRUE(result.hasTrailingQuestion);
        EXPECT_TRUE(result.questions.empty());
        EXPECT_EQ(result.trailing.number, 9);
        EXPECT_TRUE(result.trailing.options.size() == 1);
    }
}

// 2. Single question, one clean wobbly blue circle around C.
EXAM_TEST_CASE(detectsSingleBlueCircleAroundC)
{
    SyntheticExam exam;
    const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 100);
    circleAroundBox(exam.image(), question.options[2].box, 1.5, kBluePenBgr, 0xE4000001ull);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.questions.size() == 1);
    EXPECT_TRUE(result.uncertainQuestions.empty());
    EXPECT_TRUE(!result.hasTrailingQuestion);
    expectOptionStates(result, 0,
                       {CircledState::NotCircled, CircledState::NotCircled,
                        CircledState::Circled, CircledState::NotCircled},
                       "blue circle around C");
    if (result.questions.size() == 1 && result.questions[0].options.size() == 4) {
        const ExamOptionCircle& optionC = result.questions[0].options[2];
        EXPECT_EQ(optionC.letter, 'C');
        if (!(optionC.ringCoverage >= kCircleRingCoverageMin)) {
            std::fprintf(stderr, "C ringCoverage = %.4f (min %.2f)\n", optionC.ringCoverage,
                         kCircleRingCoverageMin);
        }
        EXPECT_TRUE(optionC.ringCoverage >= kCircleRingCoverageMin);
        EXPECT_TRUE(result.questions[0].options[0].ringCoverage == 0.0);
        EXPECT_TRUE(result.questions[0].options[1].ringCoverage == 0.0);
        EXPECT_TRUE(result.questions[0].options[3].ringCoverage == 0.0);
    }
}

// 3. All four options plain (no ink): unanswered is a valid outcome, not
// uncertain.
EXAM_TEST_CASE(plainQuestionIsUnansweredNotUncertain)
{
    SyntheticExam exam;
    exam.addCompleteQuestion(1, 100);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.questions.size() == 1);
    EXPECT_TRUE(result.uncertainQuestions.empty());
    expectOptionStates(result, 0,
                       {CircledState::NotCircled, CircledState::NotCircled,
                        CircledState::NotCircled, CircledState::NotCircled},
                       "plain options");
    if (result.questions.size() == 1) {
        for (const ExamOptionCircle& option : result.questions[0].options) {
            EXPECT_TRUE(option.ringCoverage == 0.0);
        }
    }
}

// 4. Purple/violet pen variant.
EXAM_TEST_CASE(detectsPurpleCircle)
{
    SyntheticExam exam;
    const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 100);
    circleAroundBox(exam.image(), question.options[1].box, 1.5, kPurplePenBgr, 0xE4000004ull);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.uncertainQuestions.empty());
    expectOptionStates(result, 0,
                       {CircledState::NotCircled, CircledState::Circled,
                        CircledState::NotCircled, CircledState::NotCircled},
                       "purple circle around B");
    if (result.questions.size() == 1 && result.questions[0].options.size() == 4) {
        EXPECT_EQ(result.questions[0].options[1].letter, 'B');
        EXPECT_TRUE(result.questions[0].options[1].ringCoverage >= kCircleRingCoverageMin);
    }
}

// 5. Partial arc (~4 of 12 sectors) -> Uncertain, question flagged.
EXAM_TEST_CASE(partialArcIsUncertain)
{
    SyntheticExam exam;
    const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 100);
    const cv::Rect& boxB = question.options[1].box;
    const cv::Point2d center = boxCenter(boxB);
    drawWobblyArc(exam.image(), center.x, center.y, 1.5 * boxB.width * 0.5,
                  1.5 * boxB.height * 0.5, -2.2, 1.9, kBluePenBgr, 0xE4000005ull);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(result.ok());
    expectOptionStates(result, 0,
                       {CircledState::NotCircled, CircledState::Uncertain,
                        CircledState::NotCircled, CircledState::NotCircled},
                       "partial arc around B");
    EXPECT_TRUE(hasUncertainQuestion(result, 1));
    if (result.questions.size() == 1 && result.questions[0].options.size() == 4) {
        const ExamOptionCircle& optionB = result.questions[0].options[1];
        EXPECT_TRUE(optionB.ringCoverage < kCircleRingCoverageMin);
        std::printf("partial arc ringCoverage = %.4f\n", optionB.ringCoverage);
    }
}

// 6. Two circles on one question -> both Circled, question flagged (never
// guess which).
EXAM_TEST_CASE(twoCirclesOnOneQuestionAreFlagged)
{
    SyntheticExam exam;
    const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 100);
    circleAroundBox(exam.image(), question.options[0].box, 1.5, kBluePenBgr, 0xE4000006ull);
    circleAroundBox(exam.image(), question.options[1].box, 1.5, kPurplePenBgr, 0xE4000007ull);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(result.ok());
    expectOptionStates(result, 0,
                       {CircledState::Circled, CircledState::Circled,
                        CircledState::NotCircled, CircledState::NotCircled},
                       "two circles A and B");
    EXPECT_TRUE(hasUncertainQuestion(result, 1));
}

// 7. Black / low-spread ink around an option -> NotCircled by the color rule,
// and the question is NOT uncertain (no colored evidence).
EXAM_TEST_CASE(lowSpreadInkIsNotDetected)
{
    SyntheticExam exam;
    const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 100);
    circleAroundBox(exam.image(), question.options[3].box, 1.5, kLowSpreadPenBgr, 0xE4000008ull);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.uncertainQuestions.empty());
    expectOptionStates(result, 0,
                       {CircledState::NotCircled, CircledState::NotCircled,
                        CircledState::NotCircled, CircledState::NotCircled},
                       "low-spread ink around D");
    if (result.questions.size() == 1) {
        for (const ExamOptionCircle& option : result.questions[0].options) {
            EXPECT_TRUE(option.ringCoverage == 0.0);
        }
    }
}

// 8. Trailing question: the layout's trailing marker is evaluated like any
// other question and reported in ExamCircleResult::hasTrailingQuestion /
// trailing (mirroring ExamLayout). The last option of the trailing question
// is circled.
EXAM_TEST_CASE(trailingQuestionIsEvaluated)
{
    SyntheticExam exam;
    exam.addCompleteQuestion(1, 100);
    ExamQuestionLayout& trailing = exam.addPartialQuestion(2, 660, 2);
    ExamLayout layout = exam.layout();
    layout.questions.pop_back();
    layout.hasTrailingQuestion = true;
    layout.trailing = trailing;
    circleAroundBox(exam.image(), trailing.options[1].box, 1.5, kBluePenBgr, 0xE4000009ull);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), layout, error);
    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.hasTrailingQuestion);
    EXPECT_TRUE(result.questions.size() == 1);
    EXPECT_TRUE(result.uncertainQuestions.empty());
    expectOptionStates(result, 0,
                       {CircledState::NotCircled, CircledState::NotCircled,
                        CircledState::NotCircled, CircledState::NotCircled},
                       "complete question before trailing");
    EXPECT_EQ(result.trailing.number, 2);
    EXPECT_TRUE(result.trailing.options.size() == 2);
    if (result.trailing.options.size() == 2) {
        EXPECT_EQ(result.trailing.options[0].letter, 'A');
        EXPECT_EQ(result.trailing.options[0].state, CircledState::NotCircled);
        EXPECT_EQ(result.trailing.options[1].letter, 'B');
        EXPECT_EQ(result.trailing.options[1].state, CircledState::Circled);
        EXPECT_TRUE(result.trailing.options[1].ringCoverage >= kCircleRingCoverageMin);
    }

    // A trailing marker with zero options (all options continue on the next
    // page) is also handled: no options, no uncertainty.
    ExamLayout emptyTrailing;
    emptyTrailing.questions = layout.questions;
    emptyTrailing.hasTrailingQuestion = true;
    emptyTrailing.trailing.number = 2;
    emptyTrailing.trailing.box = layout.trailing.box;
    ExamCircleError emptyError;
    const ExamCircleResult emptyResult =
        detectCircledAnswers(exam.image(), emptyTrailing, emptyError);
    EXPECT_TRUE(emptyResult.ok());
    EXPECT_TRUE(emptyResult.hasTrailingQuestion);
    EXPECT_TRUE(emptyResult.trailing.options.empty());
    EXPECT_TRUE(emptyResult.uncertainQuestions.empty());
    EXPECT_EQ(emptyResult.trailing.number, 2);
}

// 9. Ring variance sweep: 10 seeds x 2 colors x 2 sizes around option
// letters, all must classify Circled. Reports the minimum ringCoverage.
EXAM_TEST_CASE(wobblyRingVarianceSweep)
{
    const cv::Scalar colors[] = {kBluePenBgr, kPurplePenBgr};
    const char* colorNames[] = {"blue", "purple"};
    const double sizes[] = {1.3, 1.7};
    double minCoverage = 1.0;
    int sweepCount = 0;
    int failures = 0;

    for (int seedIndex = 0; seedIndex < 10; ++seedIndex) {
        for (int colorIndex = 0; colorIndex < 2; ++colorIndex) {
            for (int sizeIndex = 0; sizeIndex < 2; ++sizeIndex) {
                const std::uint64_t seed = 0x5EED0000ull
                    + static_cast<std::uint64_t>(seedIndex * 100 + colorIndex * 10 + sizeIndex);
                const int markedOption = (seedIndex + colorIndex + sizeIndex) % 4;
                SyntheticExam exam(900, 620);
                const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 80);
                circleAroundBox(exam.image(), question.options[markedOption].box,
                                sizes[sizeIndex], colors[colorIndex], seed);

                ExamCircleError error;
                const ExamCircleResult result =
                    detectCircledAnswers(exam.image(), exam.layout(), error);
                bool ok = error.ok() && result.questions.size() == 1
                    && result.questions[0].options.size() == 4
                    && result.uncertainQuestions.empty();
                if (ok) {
                    for (int index = 0; index < 4; ++index) {
                        const CircledState expected =
                            index == markedOption ? CircledState::Circled
                                                  : CircledState::NotCircled;
                        ok = ok && result.questions[0].options[static_cast<std::size_t>(index)]
                                       .state == expected;
                    }
                }
                if (!ok) {
                    ++failures;
                    std::fprintf(stderr,
                                 "sweep FAILED seed=%d color=%s size=%.1f option=%d\n",
                                 seedIndex, colorNames[colorIndex], sizes[sizeIndex],
                                 markedOption);
                    if (result.questions.size() == 1) {
                        for (const ExamOptionCircle& option : result.questions[0].options) {
                            std::fprintf(stderr, "    %c=%s(%.3f)\n", option.letter,
                                         stateName(option.state), option.ringCoverage);
                        }
                    }
                }
                if (result.questions.size() == 1
                    && static_cast<std::size_t>(markedOption)
                        < result.questions[0].options.size()) {
                    const double coverage =
                        result.questions[0].options[static_cast<std::size_t>(markedOption)]
                            .ringCoverage;
                    if (coverage < minCoverage) {
                        minCoverage = coverage;
                    }
                }
                ++sweepCount;
            }
        }
    }
    std::printf("wobbly ring sweep: %d cases, %d failures, min ringCoverage = %.4f\n",
                sweepCount, failures, minCoverage);
    EXPECT_EQ(failures, 0);
    EXPECT_EQ(sweepCount, 40);
    EXPECT_TRUE(minCoverage >= kCircleRingCoverageMin);
}

// 10. Noise robustness: stray short colored strokes that do not enclose the
// letter are Uncertain, never Circled.
EXAM_TEST_CASE(strayStrokesAreUncertainNotCircled)
{
    SyntheticExam exam;
    const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 100);

    // A short tick just outside the top-right corner of option A's box.
    const cv::Rect& boxA = question.options[0].box;
    cv::line(exam.image(), cv::Point(boxA.x + boxA.width + 3, boxA.y - 12),
             cv::Point(boxA.x + boxA.width + 15, boxA.y), kBluePenBgr, 3, cv::LINE_8);

    // A small flat stroke under option C's box (covers only a couple of
    // sectors, nowhere near a ring).
    const cv::Rect& boxC = question.options[2].box;
    cv::line(exam.image(), cv::Point(boxC.x - 4, boxC.y + boxC.height + 12),
             cv::Point(boxC.x + boxC.width - 10, boxC.y + boxC.height + 12), kPurplePenBgr,
             3, cv::LINE_8);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(result.ok());
    expectOptionStates(result, 0,
                       {CircledState::Uncertain, CircledState::NotCircled,
                        CircledState::Uncertain, CircledState::NotCircled},
                       "stray strokes on A and C");
    EXPECT_TRUE(hasUncertainQuestion(result, 1));
    if (result.questions.size() == 1 && result.questions[0].options.size() == 4) {
        for (const ExamOptionCircle& option : result.questions[0].options) {
            if (option.state == CircledState::Circled) {
                std::fprintf(stderr, "stray ink misread as Circled: %c coverage=%.3f\n",
                             option.letter, option.ringCoverage);
            }
            EXPECT_TRUE(option.state != CircledState::Circled);
        }
    }
}

// 11. Distributed dashes: eight short disconnected strokes placed around the
// letter cover all sectors and their union bbox spans the centre - but they
// form no contour. Must be Uncertain, never Circled.
EXAM_TEST_CASE(distributedDashesAreUncertainNotCircled)
{
    SyntheticExam exam;
    const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 100);
    const cv::Rect& boxA = question.options[0].box;
    const cv::Point2d center = boxCenter(boxA);
    const double radius = 2.0 * static_cast<double>(std::max(boxA.width, boxA.height)) * 0.5;
    for (int step = 0; step < 8; ++step) {
        const double angle =
            kTwoPi * static_cast<double>(step) / 8.0 + 0.39; // stagger between sectors
        const cv::Point from(
            static_cast<int>(center.x + radius * 0.9 * std::cos(angle)),
            static_cast<int>(center.y + radius * 0.9 * std::sin(angle)));
        const cv::Point to(
            static_cast<int>(center.x + radius * 1.1 * std::cos(angle)),
            static_cast<int>(center.y + radius * 1.1 * std::sin(angle)));
        cv::line(exam.image(), from, to, kBluePenBgr, 4, cv::LINE_8);
    }

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(result.ok());
    expectOptionStates(result, 0,
                       {CircledState::Uncertain, CircledState::NotCircled,
                        CircledState::NotCircled, CircledState::NotCircled},
                       "distributed dashes around A");
    EXPECT_TRUE(hasUncertainQuestion(result, 1));
}

// 12. A full ring around option A merged (via a connecting stroke) with a
// partial arc around option B: the shared component must not silently
// vanish for B when neighbour attribution excludes the confident ring's
// component. With substantial connected ink at B's letter, B stays
// Uncertain and the question goes to operator review - never a clean
// single answer.
EXAM_TEST_CASE(connectedRingAndPartialArcStaysUncertain)
{
    SyntheticExam exam;
    const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 100);
    const cv::Rect& boxA = question.options[0].box;
    const cv::Rect& boxB = question.options[1].box;
    const cv::Point2d centerA = boxCenter(boxA);
    const cv::Point2d centerB = boxCenter(boxB);

    // Full ring around A.
    drawWobblyCircle(exam.image(), centerA.x, centerA.y,
                     1.4 * static_cast<double>(boxA.width) * 0.5,
                     1.4 * static_cast<double>(boxA.height) * 0.5, kBluePenBgr, 0x1234);
    // Partial arc (~2 radians, well below a ring) around B, extended to
    // touch A's ring so both marks form ONE connected component.
    const double radiusB = 1.5 * static_cast<double>(boxB.width) * 0.5;
    const double angleToA = std::atan2(centerA.y - centerB.y, centerA.x - centerB.x);
    CircleTestLcg rng(0x5678);
    std::vector<cv::Point> points;
    const int stepCount = 26;
    for (int step = 0; step <= stepCount; ++step) {
        const double angle = angleToA + 2.0 * (static_cast<double>(step) / stepCount - 0.5);
        points.emplace_back(
            static_cast<int>(std::lround(centerB.x + radiusB * 1.05 * std::cos(angle))),
            static_cast<int>(std::lround(centerB.y + radiusB * 1.05 * std::sin(angle))));
    }
    const std::vector<std::vector<cv::Point>> curves{points};
    cv::polylines(exam.image(), curves, false, kBluePenBgr, 3, cv::LINE_8);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(result.ok());
    expectOptionStates(result, 0,
                       {CircledState::Circled, CircledState::Uncertain,
                        CircledState::NotCircled, CircledState::NotCircled},
                       "ring around A connected to partial arc around B");
    EXPECT_TRUE(hasUncertainQuestion(result, 1));
}

// 13. Ring-like components are exempt from the print rules BEFORE the
// container rule runs (a component covering >= 8/12 annulus sectors and
// enclosing a letter core is student ink regardless of where it sits).
// Geometrically, with the current constants (glyph inflation 1.15 >
// container inflation 1.05) a ring that clears the glyph zone always
// clears the container too, so the ordering is defense-in-depth; this
// case pins it by encircling a letter of a LETTER-LIKE option box (whole
// box is the glyph zone) whose ring's inner arcs run inside the glyph
// zone while the ring as a whole must still be detected.
EXAM_TEST_CASE(ringAroundLetterLikeBoxIsDetected)
{
    SyntheticExam exam;
    const ExamQuestionLayout& question = exam.addCompleteQuestion(1, 100);
    const cv::Rect& boxC = question.options[2].box;
    const cv::Point2d center = boxCenter(boxC);
    drawWobblyCircle(exam.image(), center.x, center.y,
                     1.5 * static_cast<double>(boxC.width) * 0.5,
                     1.6 * static_cast<double>(boxC.height) * 0.5, kPurplePenBgr, 0x9ABC);

    ExamCircleError error;
    const ExamCircleResult result = detectCircledAnswers(exam.image(), exam.layout(), error);
    EXPECT_TRUE(result.ok());
    expectOptionStates(result, 0,
                       {CircledState::NotCircled, CircledState::NotCircled,
                        CircledState::Circled, CircledState::NotCircled},
                       "ring around C of a letter-like box");
    EXPECT_TRUE(!hasUncertainQuestion(result, 1));
}

int main()
{
    return exam_scanner::test::runAllTests();
}
