#pragma once

// Shared helpers for the core domain unit tests (answer key, results,
// grading). Header-only and dependency-free apart from core, so any test
// executable that links exam_scanner::core can use it.

#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/core/question.hpp>

#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::test {

// Shorthand for the MarkState enumerators so rule tables in tests stay
// readable: {Empty, Filled, Empty, Empty} instead of
// {MarkState::Empty, MarkState::Filled, ...}.
inline constexpr core::MarkState Empty = core::MarkState::Empty;
inline constexpr core::MarkState Circled = core::MarkState::Circled;
inline constexpr core::MarkState Filled = core::MarkState::Filled;
inline constexpr core::MarkState Crossed = core::MarkState::Crossed;
inline constexpr core::MarkState Uncertain = core::MarkState::Uncertain;

/// Builds a raw answer key for questions 1..N from compact answer strings.
/// Each string lists the correct option letters of one question:
/// {"A", "AC", "B"} -> question 1 SingleChoice (A), question 2
/// MultipleChoice (A, C), question 3 SingleChoice (B). An empty string
/// yields a question with no correct answers, which is an invalid key
/// (handy for validation-error tests).
inline core::AnswerKey makeKey(const std::vector<std::string>& answerStrings,
                               int optionCount = 4,
                               std::string examCode = "101")
{
    core::AnswerKey key;
    key.examCode = std::move(examCode);
    key.optionCount = optionCount;

    int number = 1;
    for (const std::string& answers : answerStrings) {
        core::AnswerKeyEntry entry;
        entry.number = number;
        ++number;
        for (const char letter : answers) {
            entry.correctAnswers.emplace_back(1, letter);
        }
        key.entries.push_back(std::move(entry));
    }
    return key;
}

} // namespace exam_scanner::test
