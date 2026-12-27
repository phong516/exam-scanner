#pragma once

#include <string>
#include <vector>

namespace exam_scanner::core {

/// Recognized state of a single answer option on a sheet (spec §5).
///
/// There is exactly one state per option: "a crossed-out option overrides
/// a previous circle or fill on that same option" (spec §5), and
/// recognition resolves that override before grading ever sees the mark.
/// A crossed option is therefore always reported as `Crossed`, never as a
/// combination, and the grading engine treats `Crossed` as a confident
/// "not selected" — like `Empty`, but with a visible mark on the sheet.
enum class MarkState {
    Empty,
    Circled,
    Filled,
    Crossed,
    Uncertain,
};

/// Selection semantics of a question, derived from the answer key
/// (spec §3.1): exactly one correct answer -> SingleChoice, more than one
/// correct answer -> MultipleChoice.
enum class QuestionType {
    SingleChoice,
    MultipleChoice,
};

/// Final recognition status of a question after the selection rules of
/// spec §5.1 / §5.2 have been applied (spec §5.3).
enum class QuestionStatus {
    /// At least one valid answer was confidently identified.
    Answered,
    /// Every option is confidently recognized as empty (a valid
    /// recognition result, not a failure).
    Unanswered,
    /// The student's answer cannot be determined confidently; never
    /// guessed or counted as correct.
    Uncertain,
    /// Detected marks violate the question selection rules (e.g. two
    /// selected options in a single-choice question).
    Invalid,
};

/// Outcome of grading one question for one student (spec §6.2).
struct QuestionResult {
    int questionNumber = 0;
    QuestionType type = QuestionType::SingleChoice;
    /// Options the student confidently selected, as upper-case option
    /// letters ("A", "B", ...) in option order. Empty for Unanswered;
    /// may be empty for Uncertain; never "N/A" or another placeholder
    /// (spec §5.3). For Invalid it lists every selection that caused the
    /// violation so the teacher can see what was marked.
    std::vector<std::string> selectedAnswers;
    /// Correct options from the answer key, normalized (upper-case,
    /// sorted, unique, see core::buildQuestionKeys).
    std::vector<std::string> correctAnswers;
    QuestionStatus status = QuestionStatus::Unanswered;
    /// True only for a confirmed-correct answer: status is Answered and
    /// the selected answers equal the correct answers. False for
    /// Unanswered, Invalid and Uncertain (spec §6.1).
    bool isCorrect = false;
};

} // namespace exam_scanner::core
