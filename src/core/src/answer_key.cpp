#include <exam_scanner/core/answer_key.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::core {
namespace {

bool isAsciiWhitespace(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::string trim(const std::string& text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && isAsciiWhitespace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && isAsciiWhitespace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
}

char toUpperAscii(char c)
{
    if (c >= 'a' && c <= 'z') {
        return static_cast<char>(c - 'a' + 'A');
    }
    return c;
}

std::string normalizeAnswer(const std::string& raw)
{
    std::string answer = trim(raw);
    for (char& c : answer) {
        c = toUpperAscii(c);
    }
    return answer;
}

AnswerKeyError makeError(AnswerKeyErrorCode code, int questionNumber, std::string message)
{
    AnswerKeyError error;
    error.code = code;
    error.questionNumber = questionNumber;
    error.message = std::move(message);
    return error;
}

/// Validates and normalizes one key. Returns either the first error found
/// or the gradable question list; both public functions share this path
/// so they can never disagree.
AnswerKeyBuildResult build(const AnswerKey& key)
{
    AnswerKeyBuildResult result;

    if (trim(key.examCode).empty()) {
        result.error = makeError(AnswerKeyErrorCode::EmptyExamCode, 0,
                                 "exam code must not be empty");
        return result;
    }

    if (key.optionCount < 0 || key.optionCount > kMaxOptionsPerQuestion) {
        result.error = makeError(AnswerKeyErrorCode::InvalidOptionCount, 0,
                                 "option count must be 0 (unknown) or 1.."
                                     + std::to_string(kMaxOptionsPerQuestion));
        return result;
    }

    if (key.entries.empty()) {
        result.error = makeError(AnswerKeyErrorCode::NoQuestions, 0,
                                 "answer key has no questions");
        return result;
    }

    // Question numbers must be positive, unique, ordered and contiguous
    // starting at 1. Duplicates are reported before gaps/ordering so the
    // error is deterministic regardless of where the gap sits.
    std::set<int> seenNumbers;
    for (const AnswerKeyEntry& entry : key.entries) {
        if (entry.number < 1) {
            result.error = makeError(AnswerKeyErrorCode::InvalidQuestionNumber, entry.number,
                                     "question number must be 1 or greater");
            return result;
        }
        if (!seenNumbers.insert(entry.number).second) {
            result.error = makeError(AnswerKeyErrorCode::DuplicateQuestionNumber, entry.number,
                                     "duplicate question number " + std::to_string(entry.number));
            return result;
        }
    }
    for (std::size_t i = 0; i < key.entries.size(); ++i) {
        const int expected = static_cast<int>(i) + 1;
        if (key.entries[i].number != expected) {
            result.error = makeError(AnswerKeyErrorCode::NonContiguousQuestionNumbers,
                                     key.entries[i].number,
                                     "expected question " + std::to_string(expected)
                                         + " but found question "
                                         + std::to_string(key.entries[i].number));
            return result;
        }
    }

    result.questions.reserve(key.entries.size());
    for (const AnswerKeyEntry& entry : key.entries) {
        if (entry.correctAnswers.empty()) {
            result.error = makeError(AnswerKeyErrorCode::EmptyCorrectAnswers, entry.number,
                                     "question " + std::to_string(entry.number)
                                         + " has no correct answers");
            result.questions.clear();
            return result;
        }

        std::vector<std::string> normalized;
        normalized.reserve(entry.correctAnswers.size());
        for (const std::string& raw : entry.correctAnswers) {
            const std::string answer = normalizeAnswer(raw);
            if (answer.size() != 1 || answer[0] < 'A' || answer[0] > 'Z') {
                result.error = makeError(AnswerKeyErrorCode::InvalidAnswerOption, entry.number,
                                         "correct answer \"" + raw
                                             + "\" is not a single letter A-Z");
                result.questions.clear();
                return result;
            }
            if (key.optionCount > 0) {
                const int optionIndex = answer[0] - 'A';
                if (optionIndex >= key.optionCount) {
                    result.error = makeError(
                        AnswerKeyErrorCode::AnswerOptionOutOfRange, entry.number,
                        "correct answer \"" + answer + "\" exceeds option count "
                            + std::to_string(key.optionCount));
                    result.questions.clear();
                    return result;
                }
            }
            if (std::find(normalized.begin(), normalized.end(), answer) != normalized.end()) {
                result.error = makeError(AnswerKeyErrorCode::DuplicateCorrectAnswer, entry.number,
                                         "duplicate correct answer \"" + answer + "\"");
                result.questions.clear();
                return result;
            }
            normalized.push_back(answer);
        }

        std::sort(normalized.begin(), normalized.end());

        QuestionKey question;
        question.number = entry.number;
        question.type = normalized.size() == 1 ? QuestionType::SingleChoice
                                               : QuestionType::MultipleChoice;
        question.correctAnswers = std::move(normalized);
        result.questions.push_back(std::move(question));
    }

    return result;
}

} // namespace

AnswerKeyError validateAnswerKey(const AnswerKey& key)
{
    return build(key).error;
}

AnswerKeyBuildResult buildQuestionKeys(const AnswerKey& key)
{
    return build(key);
}

} // namespace exam_scanner::core
