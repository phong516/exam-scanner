#pragma once

// Shared helpers for the grading unit tests. Requires linking both
// exam_scanner::core and exam_scanner::grading.

#include <exam_scanner/core/question.hpp>
#include <exam_scanner/grading/classify.hpp>

#include "DomainFixtures.hpp"

#include <utility>
#include <vector>

namespace exam_scanner::test {

/// Builds a grading QuestionMarks entry for the given 1-based question
/// number, e.g. makeMarks(2, {Empty, Filled, Empty, Empty}).
inline grading::QuestionMarks makeMarks(int questionNumber, std::vector<core::MarkState> optionStates)
{
    grading::QuestionMarks marks;
    marks.questionNumber = questionNumber;
    marks.optionStates = std::move(optionStates);
    return marks;
}

} // namespace exam_scanner::test
