#include <exam_scanner/core/result.hpp>

#include <algorithm>

namespace exam_scanner::core {

int StudentResult::totalQuestions() const noexcept
{
    return static_cast<int>(answers.size());
}

int StudentResult::correctCount() const noexcept
{
    return static_cast<int>(std::count_if(
        answers.begin(), answers.end(), [](const QuestionResult& answer) {
            // Defensive: only a confirmed-correct *Answered* question counts
            // (spec §6.1). The grading engine never sets isCorrect on a
            // non-Answered question, but the aggregate must stay honest even
            // for hand-built results.
            return answer.isCorrect && answer.status == QuestionStatus::Answered;
        }));
}

int StudentResult::uncertainCount() const noexcept
{
    return static_cast<int>(
        std::count_if(answers.begin(), answers.end(), [](const QuestionResult& answer) {
            return answer.status == QuestionStatus::Uncertain;
        }));
}

int StudentResult::unansweredCount() const noexcept
{
    return static_cast<int>(
        std::count_if(answers.begin(), answers.end(), [](const QuestionResult& answer) {
            return answer.status == QuestionStatus::Unanswered;
        }));
}

int StudentResult::invalidCount() const noexcept
{
    return static_cast<int>(
        std::count_if(answers.begin(), answers.end(), [](const QuestionResult& answer) {
            return answer.status == QuestionStatus::Invalid;
        }));
}

} // namespace exam_scanner::core
