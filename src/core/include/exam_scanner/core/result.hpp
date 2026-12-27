#pragma once

#include <exam_scanner/core/question.hpp>

#include <string>
#include <vector>

namespace exam_scanner::core {

/// Grading outcome for one student (spec §6.2).
///
/// `answers` holds one QuestionResult per question of the exam key, in
/// key order. The aggregate counts are deliberately *not* stored fields:
/// they are computed from `answers` on demand, so they can never drift
/// out of sync with the per-question data. They remain the same numbers
/// the spec's sketch keeps as fields (correctCount, totalQuestions,
/// uncertainCount, unansweredCount, invalidCount).
struct StudentResult {
    std::string name;
    std::string className;
    std::string examCode;
    std::vector<QuestionResult> answers;

    /// Number of graded questions. Always includes Unanswered, Invalid
    /// and Uncertain questions (spec §6.1).
    int totalQuestions() const noexcept;

    /// Questions whose answer is confirmed correct
    /// (QuestionResult::isCorrect). Unanswered, Invalid and Uncertain
    /// never count.
    int correctCount() const noexcept;

    /// Questions with status Uncertain. Never counted as correct.
    int uncertainCount() const noexcept;

    /// Questions with status Unanswered.
    int unansweredCount() const noexcept;

    /// Questions with status Invalid.
    int invalidCount() const noexcept;

    /// True when at least one answer is Uncertain: the score is
    /// provisional and requires teacher review (spec §6.1, §5.4).
    bool isProvisional() const noexcept { return uncertainCount() > 0; }
};

} // namespace exam_scanner::core
