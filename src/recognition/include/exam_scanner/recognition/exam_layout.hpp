#pragma once

#include <exam_scanner/recognition/page_text_line.hpp>

#include <opencv2/core.hpp>

#include <string>
#include <vector>

namespace exam_scanner::recognition {

/// Machine-readable reason why a page's exam layout was rejected (M8 E3,
/// docs/EXAM-PAPER-SCANNING.md section 3.2). Any anomaly rejects the page for
/// operator review instead of guessing (the project's never-guess rule).
enum class ExamLayoutErrorCode {
    None,
    /// No "Câu N" marker found on the page.
    NoQuestions,
    /// Question numbers are not strictly ascending by 1 (gap, duplicate or
    /// descent), or the first question number is not positive.
    NonSequentialQuestions,
    /// An option line cannot be assigned to a question (e.g. options before
    /// the first question marker), a question has a duplicated option letter,
    /// or an option box lies above its question marker.
    AmbiguousOptions,
    /// A question other than the page's last one is missing one of A-D.
    MissingOptions,
};

/// Expected failure returned by the exam layout reconstruction. Carried by
/// value; never thrown (see docs/ARCHITECTURE.md section 5).
struct ExamLayoutError {
    ExamLayoutErrorCode code = ExamLayoutErrorCode::None;
    /// English diagnostic for logs and tests. User-facing Vietnamese messages
    /// are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == ExamLayoutErrorCode::None; }
};

/// One option line ("A." .. "D.") assigned to a question, at its recognized
/// line position.
struct ExamOptionLayout {
    /// Option letter 'A'..'D'.
    char letter = 0;
    /// Box of the recognized option line.
    cv::Rect box;
    /// Recognized text of the option line (diagnostics; M8 E5).
    std::string text;
};

/// One question ("Câu N") with its option lines.
struct ExamQuestionLayout {
    /// Question number parsed from "Câu N".
    int number = 0;
    /// Box of the marker line.
    cv::Rect box;
    /// Options in letter order A, B, C, D; exactly A-D for complete questions.
    std::vector<ExamOptionLayout> options;
};

/// Result of parsing recognized page lines into the exam's question/option
/// structure.
struct ExamLayout {
    /// Complete questions in ascending question-number order.
    std::vector<ExamQuestionLayout> questions;
    /// The page's LAST marker may have incomplete options - possibly none,
    /// when all of them continue on the next page (multi-page exams, M8 E7).
    /// Not an error.
    bool hasTrailingQuestion = false;
    /// The last marker with its partial options (letter order, possibly
    /// empty). Valid only when hasTrailingQuestion is true.
    ExamQuestionLayout trailing;
};

/// Parses recognized page lines into the exam layout (M8 E3,
/// docs/EXAM-PAPER-SCANNING.md section 3.2). Deterministic, pure, never
/// throws. Any structural anomaly returns an empty layout with `error` filled
/// and the caller must reject the page for operator review - never guess.
///
/// Structure rules: a question marker is a line that STARTS with "câu"
/// (case-insensitive, uppercase "Â" folds to "â"; the no-diacritic form
/// "cau" also matches because OCR measurably drops the circumflex on marker
/// lines - the anchor plus the number token carry the meaning. Other
/// diacritics like "cầu" do not match), optionally followed by whitespace,
/// then 1-3 digits without a leading zero, followed by end-of-text,
/// whitespace or punctuation. Anchoring at the line start and delimiting the
/// number keep prose references ("xem lại câu 2") and digit-leading stems
/// ("Câu 1. 2 chất...") from shifting the parsed number. Question numbers
/// must ascend by 1 (the first marker may be any N >= 1 so continuation
/// pages parse). Option lines are the non-marker lines whose
/// whitespace-stripped text starts with A-D followed by '.'; they belong to
/// the last marker before them in line order. Every question except the
/// page's last must have exactly A, B, C, D once each; the last question may
/// have any subset of A-D, including none (all its options continue on the
/// next page) - reported as `trailing`, not an error. All other lines
/// (wrapped stems, figure labels) carry no layout meaning and are ignored.
ExamLayout reconstructExamLayout(const std::vector<PageTextLine>& lines,
                                 ExamLayoutError& error);

} // namespace exam_scanner::recognition
