#pragma once

#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/core/result.hpp>
#include <exam_scanner/grading/classify.hpp>

#include <string>
#include <vector>

namespace exam_scanner::grading {

/// Grades one question: classifies the mark states (spec §5) and compares
/// the selected answers with the key's correct answers (spec §6.1).
///
/// isCorrect is true only for an Answered question whose selected letters
/// equal the key's correct letters. Unanswered, Invalid and Uncertain
/// are incorrect; an Uncertain answer is never guessed or treated as
/// confirmed correct, even when its confident selections happen to match
/// the key.
core::QuestionResult scoreQuestion(const core::QuestionKey& key,
                                   const std::vector<core::MarkState>& optionStates);

/// Same as above for an already computed classification. The comparison
/// is order-insensitive, so a QuestionKey built by hand with unsorted
/// correctAnswers still scores correctly.
core::QuestionResult scoreQuestion(const core::QuestionKey& key,
                                   const Classification& classification);

/// Machine-readable reason why grading could not produce a result.
enum class GradeErrorCode {
    None,
    /// The answer key failed core::validateAnswerKey; see
    /// GradeError::keyError for the specific problem.
    InvalidAnswerKey,
    /// A question of the key has no recognized marks in the input.
    MissingQuestionMarks,
    /// The input contains two entries with the same question number.
    DuplicateQuestionMarks,
    /// The input contains marks for a question that is not in the key.
    UnexpectedQuestionMarks,
};

/// Expected failure returned by gradeStudent(). Carried by value; never
/// thrown (see docs/ARCHITECTURE.md §5).
struct GradeError {
    GradeErrorCode code = GradeErrorCode::None;
    /// Question the error refers to; 0 when not question-specific.
    int questionNumber = 0;
    /// Specific key problem when code == InvalidAnswerKey.
    core::AnswerKeyError keyError;
    /// English diagnostic for logs and tests.
    std::string message;

    bool ok() const noexcept { return code == GradeErrorCode::None; }
};

/// Result of grading one student. On failure `error.ok()` is false and
/// `student` is left default-constructed (no partial results).
struct GradeResult {
    core::StudentResult student;
    GradeError error;

    bool ok() const noexcept { return error.ok(); }
};

/// Grades one student's recognized marks against an answer key.
///
/// `marks` must contain exactly one QuestionMarks entry per question in
/// the key, in any order. Expected failures are reported in `error`
/// instead of throwing:
///  - the key fails validation                     -> InvalidAnswerKey
///  - a key question has no marks                  -> MissingQuestionMarks
///  - marks repeat a question number               -> DuplicateQuestionMarks
///  - marks reference an unknown question number   -> UnexpectedQuestionMarks
///
/// On success `student.answers` holds one QuestionResult per key
/// question, in key order, so totalQuestions() equals the number of
/// questions in the key — Unanswered, Invalid and Uncertain included
/// (spec §6.1). The exam code is copied from the key.
GradeResult gradeStudent(const core::AnswerKey& key,
                         const std::string& studentName,
                         const std::string& className,
                         const std::vector<QuestionMarks>& marks);

} // namespace exam_scanner::grading
