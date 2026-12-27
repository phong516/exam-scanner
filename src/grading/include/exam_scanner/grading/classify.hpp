#pragma once

#include <exam_scanner/core/question.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace exam_scanner::grading {

/// Recognized mark states of one question's options, in option order
/// (index 0 = option "A", 1 = "B", ...). This is the grading engine's
/// per-question input and the boundary type between recognition and
/// grading.
struct QuestionMarks {
    int questionNumber = 0;
    std::vector<core::MarkState> optionStates;
};

/// Result of applying the selection rules (spec §5.1, §5.2) to the mark
/// states of one question.
struct Classification {
    core::QuestionStatus status = core::QuestionStatus::Unanswered;
    /// Confidently selected options as option letters in option order.
    /// Empty for Unanswered. For Uncertain it holds the selections that
    /// were confidently identified (possibly none); the question still
    /// requires the teacher's review. For Invalid it holds every selected
    /// option that caused the violation.
    std::vector<std::string> selectedAnswers;
};

/// Option label for an option index: 0 -> "A", 1 -> "B", ..., 25 -> "Z",
/// 26 -> "AA", ... (bijective base-26, total for any index). Answer keys
/// only reference "A".."Z" (core::kMaxOptionsPerQuestion), so labels
/// beyond "Z" never come from a graded question in practice.
std::string optionLabel(std::size_t optionIndex);

/// Classifies one question from its per-option mark states.
///
/// Rules (spec §5.1-§5.3), where "selected" means Circled or Filled and
/// Crossed/Empty are both confidently not selected (a crossed option
/// overrides any earlier circle/fill on that option):
///
/// SingleChoice:
///  - more than one selected          -> Invalid (wins over Uncertain:
///                                       the violation is already certain)
///  - any Uncertain                   -> Uncertain
///  - exactly one selected            -> Answered
///  - none selected, no Uncertain     -> Unanswered
/// MultipleChoice:
///  - any Uncertain                   -> Uncertain (confident selections
///                                       are still collected)
///  - at least one selected           -> Answered
///  - none selected, no Uncertain     -> Unanswered
///
/// An empty optionStates list is treated as no selections and no
/// Uncertain marks, i.e. Unanswered. Pure and total: no I/O, no
/// exceptions, never guesses.
Classification classifyQuestion(core::QuestionType type,
                                const std::vector<core::MarkState>& optionStates);

} // namespace exam_scanner::grading
