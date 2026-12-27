#pragma once

#include <exam_scanner/core/question.hpp>

#include <string>
#include <vector>

namespace exam_scanner::core {

/// Maximum number of options a question can have. Correct answers are
/// single upper-case ASCII option letters "A".."Z".
inline constexpr int kMaxOptionsPerQuestion = 26;

/// One gradable question of a validated answer key.
struct QuestionKey {
    /// 1-based question number; keys are contiguous and start at 1.
    int number = 0;
    /// Derived from correctAnswers when the key is built: exactly one
    /// correct answer -> SingleChoice, more than one -> MultipleChoice.
    QuestionType type = QuestionType::SingleChoice;
    /// Normalized correct option letters: trimmed, upper-case, sorted
    /// ascending, no duplicates (produced by buildQuestionKeys).
    std::vector<std::string> correctAnswers;
};

/// Raw answer-key row, as produced by a parser or typed in by the user.
/// Letters may be lower-case or padded with whitespace until validated.
struct AnswerKeyEntry {
    int number = 0;
    std::vector<std::string> correctAnswers;
};

/// Raw answer key for one exam code (spec §3.1).
struct AnswerKey {
    std::string examCode;
    /// Expected number of options per question; 0 means "not specified",
    /// in which case only the letter range "A".."Z" is enforced.
    int optionCount = 0;
    std::vector<AnswerKeyEntry> entries;
};

/// Machine-readable reason why an answer key is unusable.
enum class AnswerKeyErrorCode {
    None,
    EmptyExamCode,
    NoQuestions,
    InvalidOptionCount,
    InvalidQuestionNumber,
    DuplicateQuestionNumber,
    NonContiguousQuestionNumbers,
    EmptyCorrectAnswers,
    InvalidAnswerOption,
    AnswerOptionOutOfRange,
    DuplicateCorrectAnswer,
};

/// Expected failure returned by answer-key validation. Carried by value;
/// never thrown (see docs/ARCHITECTURE.md §5).
struct AnswerKeyError {
    AnswerKeyErrorCode code = AnswerKeyErrorCode::None;
    /// Question the error refers to; 0 when not question-specific.
    int questionNumber = 0;
    /// English diagnostic for logs and tests. User-facing Vietnamese
    /// messages are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == AnswerKeyErrorCode::None; }
};

/// Validates a raw answer key and returns the first problem found
/// (inspect the result in this order: exam code, option count, question
/// count, question numbers, then the correct answers of each question in
/// key order). Returns `code == None` for a usable key.
AnswerKeyError validateAnswerKey(const AnswerKey& key);

/// Result of normalizing a raw answer key into gradable questions.
/// Returned by value; `error` is the expected-failure channel.
struct AnswerKeyBuildResult {
    AnswerKeyError error;
    /// Ordered questions; only populated when ok() is true.
    std::vector<QuestionKey> questions;

    bool ok() const noexcept { return error.ok(); }
};

/// Validates `key` (same rules as validateAnswerKey) and, when valid,
/// normalizes it: answer letters are trimmed, upper-cased, sorted and
/// de-duplicated, and QuestionType is derived from the number of correct
/// answers (spec §3.1). Returns an empty question list on error.
AnswerKeyBuildResult buildQuestionKeys(const AnswerKey& key);

} // namespace exam_scanner::core
