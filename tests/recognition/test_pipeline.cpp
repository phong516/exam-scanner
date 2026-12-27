// End-to-end pipeline tests (spec 4, 5.5): render a synthetic sheet,
// photograph it through a simulated camera (perspective, rotation,
// sensor noise), preprocess, recognize, and compare against the labels
// used for rendering. The last test composes M3 and M4: recognized marks
// are converted to grading::QuestionMarks and graded to a StudentResult.

#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/core/result.hpp>
#include <exam_scanner/grading/grade.hpp>
#include <exam_scanner/imaging/sheet_preprocessor.hpp>
#include <exam_scanner/recognition/geometry_bubble_recognizer.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>

#include <iostream>
#include <string>
#include <vector>

using exam_scanner::core::AnswerKeyEntry;
using exam_scanner::core::StudentResult;
using exam_scanner::grading::GradeResult;
using exam_scanner::grading::QuestionMarks;
using exam_scanner::grading::gradeStudent;
using exam_scanner::imaging::SheetPreprocessor;
using exam_scanner::recognition::GeometryBubbleRecognizer;
using exam_scanner::recognition::RecognizeResult;
using exam_scanner::test::MarkGrid;
using exam_scanner::test::MarkStyle;
using exam_scanner::test::SyntheticSheetGeometry;
using exam_scanner::test::assignMarkStyles;
using exam_scanner::test::distortSheet;
using exam_scanner::test::expectedMarkState;
using exam_scanner::test::makeCameraDistortion;
using exam_scanner::test::makeSyntheticLayout;
using exam_scanner::test::renderSheet;

namespace {

std::vector<QuestionMarks> toQuestionMarks(const RecognizeResult& recognized)
{
    std::vector<QuestionMarks> marks;
    marks.reserve(recognized.questions.size());
    for (const auto& question : recognized.questions) {
        marks.push_back(QuestionMarks{question.questionNumber, question.optionStates});
    }
    return marks;
}

} // namespace

// ---------------------------------------------------------------------------
// Camera to MarkState
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(fullPipelineMatchesTheRenderedLabels)
{
    constexpr int kQuestions = 20;
    constexpr int kOptions = 4;

    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    const MarkGrid marks = assignMarkStyles(kQuestions, kOptions, 11);
    const cv::Mat page = renderSheet(layout, marks);

    // Simulated camera: moderate rotation, mild perspective, default noise.
    const auto distortion = makeCameraDistortion(3.5, 0.06);
    const cv::Mat frame = distortSheet(page, distortion, 17);

    const SheetPreprocessor preprocessor;
    const auto preprocessed = preprocessor.process(frame);
    EXPECT_TRUE(preprocessed.ok());

    const GeometryBubbleRecognizer recognizer;
    const RecognizeResult recognized = recognizer.recognize(preprocessed.deskewed, layout);
    EXPECT_TRUE(recognized.ok());
    EXPECT_EQ(recognized.questions.size(), std::size_t(kQuestions));

    std::size_t mismatches = 0;
    for (std::size_t question = 0; question < marks.size(); ++question) {
        for (std::size_t option = 0; option < marks[question].size(); ++option) {
            const auto expected = expectedMarkState(marks[question][option]);
            if (recognized.questions[question].optionStates[option] != expected) {
                ++mismatches;
                std::cout << "  MISMATCH question " << (question + 1) << " option " << option
                          << " style " << exam_scanner::test::markStyleName(marks[question][option])
                          << ": expected " << static_cast<int>(expected) << ", got "
                          << static_cast<int>(recognized.questions[question].optionStates[option])
                          << std::endl;
            }
        }
    }
    EXPECT_EQ(mismatches, std::size_t(0));
}

EXAM_TEST_CASE(preprocessorFailureStopsThePipeline)
{
    // A blank camera frame never reaches recognition.
    const cv::Mat frame(600, 800, CV_8UC1, cv::Scalar(60));

    const SheetPreprocessor preprocessor;
    const auto preprocessed = preprocessor.process(frame);
    EXPECT_TRUE(!preprocessed.ok());
    EXPECT_TRUE(preprocessed.deskewed.empty());
}

// ---------------------------------------------------------------------------
// Composition with the grading engine (M3 + M4)
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(recognizedSheetGradesToTheExpectedScore)
{
    constexpr int kQuestions = 12;
    constexpr int kOptions = 4;

    // Answer key: every question single-choice with correct answer A.
    exam_scanner::core::AnswerKey key;
    key.examCode = "101";
    key.optionCount = kOptions;
    key.entries.reserve(kQuestions);
    for (int question = 1; question <= kQuestions; ++question) {
        key.entries.push_back(AnswerKeyEntry{question, {"A"}});
    }

    // Deliberate pattern per question:
    //   i % 3 == 0: option A filled  -> correct
    //   i % 3 == 1: option B filled  -> wrong
    //   i % 3 == 2: everything blank -> unanswered
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    MarkGrid marks(kQuestions, std::vector<MarkStyle>(kOptions, MarkStyle::Blank));
    for (int question = 0; question < kQuestions; ++question) {
        if (question % 3 == 0) {
            marks[question][0] = MarkStyle::FilledPencil; // correct answer A
        } else if (question % 3 == 1) {
            marks[question][1] = MarkStyle::FilledPencil; // wrong answer B
        }
        // question % 3 == 2 stays entirely blank (unanswered)
    }

    // Straight render (recognition accuracy under distortion is covered
    // by fullPipelineMatchesTheRenderedLabels); this test exercises the
    // composition of recognition output with grading input.
    const cv::Mat page = renderSheet(layout, marks);

    const GeometryBubbleRecognizer recognizer;
    const RecognizeResult recognized = recognizer.recognize(page, layout);
    EXPECT_TRUE(recognized.ok());

    const GradeResult graded =
        gradeStudent(key, "Nguyen Van A", "12A1", toQuestionMarks(recognized));

    EXPECT_TRUE(graded.ok());
    const StudentResult& student = graded.student;
    EXPECT_EQ(student.examCode, std::string("101"));
    EXPECT_EQ(student.totalQuestions(), kQuestions);
    EXPECT_EQ(student.correctCount(), kQuestions / 3);
    EXPECT_EQ(student.unansweredCount(), kQuestions / 3);
    EXPECT_EQ(student.uncertainCount(), 0);
    EXPECT_EQ(student.invalidCount(), 0);
    EXPECT_TRUE(!student.isProvisional());

    // Wrong answers: answered but not correct.
    int wrongAnswered = 0;
    for (const auto& answer : student.answers) {
        if (answer.status == exam_scanner::core::QuestionStatus::Answered && !answer.isCorrect) {
            ++wrongAnswered;
        }
    }
    EXPECT_EQ(wrongAnswered, kQuestions / 3);
}

EXAM_TEST_CASE(recognizedCrossedSheetGradesAsUnanswered)
{
    constexpr int kQuestions = 6;
    constexpr int kOptions = 4;

    exam_scanner::core::AnswerKey key;
    key.examCode = "101";
    key.optionCount = kOptions;
    key.entries.push_back(AnswerKeyEntry{1, {"A"}});
    key.entries.push_back(AnswerKeyEntry{2, {"B"}});
    key.entries.push_back(AnswerKeyEntry{3, {"C"}});
    key.entries.push_back(AnswerKeyEntry{4, {"D"}});
    key.entries.push_back(AnswerKeyEntry{5, {"A"}});
    key.entries.push_back(AnswerKeyEntry{6, {"B"}});

    // Question 1: crossed-out correct answer; question 2: crossed wrong
    // answer; questions 3-6: correct filled answers.
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    MarkGrid marks(kQuestions, std::vector<MarkStyle>(kOptions, MarkStyle::Blank));
    marks[0][0] = MarkStyle::CrossedOverFilled; // crossed over the correct A
    marks[1][1] = MarkStyle::Crossed;           // crossed over the correct B
    marks[2][2] = MarkStyle::FilledMarker;
    marks[3][3] = MarkStyle::FilledMarker;
    marks[4][0] = MarkStyle::FilledMarker;
    marks[5][1] = MarkStyle::FilledMarker;

    const cv::Mat page = renderSheet(layout, marks);
    const GeometryBubbleRecognizer recognizer;
    const RecognizeResult recognized = recognizer.recognize(page, layout);
    EXPECT_TRUE(recognized.ok());

    const GradeResult graded =
        gradeStudent(key, "Tran Thi B", "12A2", toQuestionMarks(recognized));
    EXPECT_TRUE(graded.ok());

    const StudentResult& student = graded.student;
    EXPECT_EQ(student.totalQuestions(), kQuestions);
    EXPECT_EQ(student.correctCount(), 4);
    EXPECT_EQ(student.unansweredCount(), 2); // crossed-out = not selected
    EXPECT_TRUE(!student.isProvisional());
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
