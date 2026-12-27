#include <exam_scanner/grading/grade.hpp>

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::grading {
namespace {

std::string describeQuestion(const char* prefix, int questionNumber)
{
    return std::string(prefix) + std::to_string(questionNumber);
}

} // namespace

core::QuestionResult scoreQuestion(const core::QuestionKey& key,
                                   const Classification& classification)
{
    core::QuestionResult result;
    result.questionNumber = key.number;
    result.type = key.type;
    result.correctAnswers = key.correctAnswers;
    result.selectedAnswers = classification.selectedAnswers;
    result.status = classification.status;

    // Only a confidently identified answer can be correct. Unanswered,
    // Invalid and Uncertain are never correct, and an Uncertain question
    // is never guessed into a correct one (spec §6.1). Both lists are
    // compared as sets so the key's answer order does not matter.
    if (classification.status == core::QuestionStatus::Answered) {
        std::vector<std::string> selected = classification.selectedAnswers;
        std::vector<std::string> correct = key.correctAnswers;
        std::sort(selected.begin(), selected.end());
        std::sort(correct.begin(), correct.end());
        result.isCorrect = selected == correct;
    }

    return result;
}

core::QuestionResult scoreQuestion(const core::QuestionKey& key,
                                   const std::vector<core::MarkState>& optionStates)
{
    return scoreQuestion(key, classifyQuestion(key.type, optionStates));
}

GradeResult gradeStudent(const core::AnswerKey& key,
                         const std::string& studentName,
                         const std::string& className,
                         const std::vector<QuestionMarks>& marks)
{
    GradeResult result;

    const core::AnswerKeyBuildResult built = core::buildQuestionKeys(key);
    if (!built.ok()) {
        result.error.code = GradeErrorCode::InvalidAnswerKey;
        result.error.questionNumber = built.error.questionNumber;
        result.error.keyError = built.error;
        result.error.message = "invalid answer key: " + built.error.message;
        return result;
    }

    // Line up the recognized marks with the key's questions. Any
    // mismatch is reported instead of guessed.
    std::vector<const QuestionMarks*> byQuestion(built.questions.size(), nullptr);
    for (const QuestionMarks& entry : marks) {
        bool known = false;
        for (std::size_t i = 0; i < built.questions.size(); ++i) {
            if (built.questions[i].number != entry.questionNumber) {
                continue;
            }
            if (byQuestion[i] != nullptr) {
                result.error.code = GradeErrorCode::DuplicateQuestionMarks;
                result.error.questionNumber = entry.questionNumber;
                result.error.message =
                    describeQuestion("duplicate marks for question ", entry.questionNumber);
                return result;
            }
            byQuestion[i] = &entry;
            known = true;
            break;
        }
        if (!known) {
            result.error.code = GradeErrorCode::UnexpectedQuestionMarks;
            result.error.questionNumber = entry.questionNumber;
            result.error.message = describeQuestion("marks for question ", entry.questionNumber)
                + " which is not in the answer key";
            return result;
        }
    }
    for (std::size_t i = 0; i < built.questions.size(); ++i) {
        if (byQuestion[i] == nullptr) {
            result.error.code = GradeErrorCode::MissingQuestionMarks;
            result.error.questionNumber = built.questions[i].number;
            result.error.message = describeQuestion("no marks for question ",
                                                    built.questions[i].number);
            return result;
        }
    }

    result.student.name = studentName;
    result.student.className = className;
    result.student.examCode = key.examCode;
    result.student.answers.reserve(built.questions.size());
    for (std::size_t i = 0; i < built.questions.size(); ++i) {
        result.student.answers.push_back(scoreQuestion(built.questions[i], byQuestion[i]->optionStates));
    }

    return result;
}

} // namespace exam_scanner::grading
