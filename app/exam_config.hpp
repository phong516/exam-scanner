#pragma once

#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/imaging/sheet_layout.hpp>

#include <QString>
#include <optional>
#include <string>

namespace exam_scanner::app {

/// Exam configuration loaded from a JSON file: the answer key plus the
/// physical answer-sheet layout of one exam code.
struct ExamConfig {
    core::AnswerKey key;
    imaging::SheetLayout layout;
};

/// Expected failure returned by loadExamConfig(). Carried by value;
/// loadExamConfig never throws for bad input. `ok()` is true when
/// `message` is empty.
struct ExamConfigError {
    std::string message;

    bool ok() const noexcept { return message.empty(); }
};

/// Loads, parses and validates an exam configuration file.
///
/// INTERIM FORMAT: this JSON schema is a temporary stand-in until the DOCX
/// answer-key/parser milestones exist (PROJECT_SPEC.md §3). It is not a
/// public interchange format and may change without notice.
///
/// Schema (see configs/demo-12q-101.json):
///
///   {
///     "examCode": "101",                  // non-empty string
///     "optionCount": 4,                   // integer, 0..26
///     "pageAspectRatio": 0.70695501,      // number, page width / height
///     "answers": {                        // question number -> letters
///       "1": "A",
///       "12": "D"
///     },
///     "layout": {
///       "studentInfoBoxes": [             // optional, may be omitted
///         { "id": "studentName", "bounds": [x, y, width, height] }
///       ],
///       "calibrationMarks": [             // exactly 4, TL, TR, BR, BL
///         { "center": [x, y], "radius": r }
///       ],
///       "questions": [
///         { "number": 1, "options": [
///             { "center": [x, y], "radius": r }
///         ] }
///       ]
///     }
///   }
///
/// Conventions:
///  - All coordinates are normalized to the deskewed page in [0,1]
///    (see imaging::SheetLayout).
///  - "radius" is radiusX, a fraction of the page WIDTH; radiusY is
///    derived as radiusX * pageAspectRatio (SheetLayout contract), so the
///    key letter only needs one radius.
///  - The value of an "answers" entry is a string of correct option
///    letters, e.g. "A" for single-choice or "AC" for multiple-choice.
///    Whitespace and commas inside the string are ignored.
///  - Because a JSON object has no order, the answer entries are sorted by
///    numeric question number before validation; layout questions keep
///    their array order (the layout validator rejects non-sequential
///    numbering).
///  - The layout's examCode is copied from the top-level "examCode".
///
/// On success returns the config and leaves `error.message` empty. On any
/// file, JSON-schema or validation failure returns std::nullopt and sets
/// `error.message` to a non-empty English diagnostic, including the
/// messages produced by core::validateAnswerKey and
/// imaging::validateSheetLayout when those reject the parsed data.
std::optional<ExamConfig> loadExamConfig(const QString& filePath, ExamConfigError& error);

} // namespace exam_scanner::app
