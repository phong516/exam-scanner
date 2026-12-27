#include <exam_scanner/grading/classify.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace exam_scanner::grading {
namespace {

bool isSelected(core::MarkState state)
{
    return state == core::MarkState::Circled || state == core::MarkState::Filled;
}

} // namespace

std::string optionLabel(std::size_t optionIndex)
{
    // Bijective base-26: A..Z, AA..AZ, BA.., ...
    std::string label;
    std::size_t index = optionIndex;
    for (;;) {
        const std::size_t letter = index % 26;
        label.insert(label.begin(), static_cast<char>('A' + static_cast<int>(letter)));
        if (index < 26) {
            break;
        }
        index = index / 26 - 1;
    }
    return label;
}

Classification classifyQuestion(core::QuestionType type,
                                const std::vector<core::MarkState>& optionStates)
{
    Classification result;

    bool hasUncertain = false;
    for (std::size_t i = 0; i < optionStates.size(); ++i) {
        const core::MarkState state = optionStates[i];
        if (state == core::MarkState::Uncertain) {
            hasUncertain = true;
        } else if (isSelected(state)) {
            result.selectedAnswers.push_back(optionLabel(i));
        }
        // Empty and Crossed are confidently "not selected". A crossed
        // option overrides any earlier circle/fill on the same option and
        // is never part of selectedAnswers (spec §5, §5.2).
    }

    const std::size_t selectedCount = result.selectedAnswers.size();

    if (type == core::QuestionType::SingleChoice) {
        if (selectedCount > 1) {
            // Two confident selections already violate the single-choice
            // rule, even if another option is uncertain, so Invalid wins
            // over Uncertain. Circle on one option plus fill on a
            // different option are two selections — they are never
            // merged into one answer (spec §5.1).
            result.status = core::QuestionStatus::Invalid;
        } else if (hasUncertain) {
            result.status = core::QuestionStatus::Uncertain;
        } else if (selectedCount == 1) {
            result.status = core::QuestionStatus::Answered;
        } else {
            result.status = core::QuestionStatus::Unanswered;
        }
    } else {
        // Multiple choice: any number of selections is valid; circled and
        // filled marks may coexist. Uncertain marks stay unresolved but
        // the confidently marked options are still collected (spec §5.2).
        if (hasUncertain) {
            result.status = core::QuestionStatus::Uncertain;
        } else if (selectedCount > 0) {
            result.status = core::QuestionStatus::Answered;
        } else {
            result.status = core::QuestionStatus::Unanswered;
        }
    }

    return result;
}

} // namespace exam_scanner::grading
