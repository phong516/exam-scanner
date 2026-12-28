#include <exam_scanner/recognition/exam_layout.hpp>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::recognition {
namespace {

const char kOptionLetters[] = {'A', 'B', 'C', 'D'};
constexpr int kOptionCount = 4;

bool isAsciiWhitespace(char character)
{
    return character == ' ' || character == '\t' || character == '\n' || character == '\r'
        || character == '\f' || character == '\v';
}

bool isAsciiDigit(char character)
{
    return character >= '0' && character <= '9';
}

/// Case-insensitive match of the UTF-8 word "câu" at `at`, ASCII letters fold
/// case and uppercase "Â" (0xC3 0x82) folds to "â" (0xC3 0xA2). The
/// no-diacritic form "cau" also matches: OCR measurably drops the circumflex
/// on marker lines (the E2 fixture read "Cau 1."), and the marker's meaning
/// is carried by the line-start anchor plus the number token, not the
/// diacritic. Other diacritics ("cầu", "cấu", "cậu") do not match.
/// On match, `consumed` receives the prefix length in bytes (4 for "câu",
/// 3 for "cau") so the caller advances exactly past the matched form.
bool matchesCauAt(const std::string& text, std::size_t at, std::size_t& consumed)
{
    if (at + 3 > text.size()) {
        return false;
    }
    const char first = text[at];
    if (first != 'c' && first != 'C') {
        return false;
    }
    const unsigned char second = static_cast<unsigned char>(text[at + 1]);
    if (second == 'a' || second == 'A') {
        const char third = text[at + 2];
        if (third == 'u' || third == 'U') {
            consumed = 3; // "cau": OCR dropped the circumflex
            return true;
        }
        return false;
    }
    if (at + 4 > text.size() || second != 0xC3) {
        return false;
    }
    const unsigned char diacritic = static_cast<unsigned char>(text[at + 2]);
    if (diacritic != 0xA2 && diacritic != 0x82) {
        return false;
    }
    const char last = text[at + 3];
    if (last == 'u' || last == 'U') {
        consumed = 4;
        return true;
    }
    return false;
}

/// Whether a character may follow the question number: end-of-text, ASCII
/// whitespace or punctuation. Letters and digits reject the marker, so
/// alphanumeric suffixes ("Câu 1a", "Câu 10x") and stems that begin with
/// digits ("Câu 1. 2 chất...") can never shift the parsed number.
bool isAllowedMarkerBoundary(char character)
{
    return isAsciiWhitespace(character) || character == '.' || character == ','
        || character == ':' || character == ';' || character == '!' || character == '?'
        || character == '(' || character == ')' || character == '[' || character == ']'
        || character == '-' || character == '"' || character == '\'';
}

/// Parses a question marker from the RAW line text. The line must START with
/// "câu" (case-insensitive, "Â" folding), optionally followed by ASCII
/// whitespace, then 1-3 digits without a leading zero, followed by
/// end-of-text, ASCII whitespace or punctuation. Because the marker is
/// anchored to the line start, prose references ("xem lại câu 2") and option
/// text mentioning another question are never markers. Returns false when
/// the line is not a marker.
bool parseQuestionMarker(const std::string& rawText, int& number)
{
    std::size_t at = 0;
    while (at < rawText.size() && isAsciiWhitespace(rawText[at])) {
        ++at;
    }
    std::size_t consumed = 0;
    if (!matchesCauAt(rawText, at, consumed)) {
        return false;
    }
    at += consumed;
    while (at < rawText.size() && isAsciiWhitespace(rawText[at])) {
        ++at;
    }
    if (at >= rawText.size() || !isAsciiDigit(rawText[at])) {
        return false;
    }
    if (rawText[at] == '0') {
        return false; // no leading zeros
    }
    int parsed = 0;
    std::size_t digitCount = 0;
    while (digitCount < 3 && at < rawText.size() && isAsciiDigit(rawText[at])) {
        parsed = parsed * 10 + (rawText[at] - '0');
        ++at;
        ++digitCount;
    }
    if (at < rawText.size()) {
        if (isAsciiDigit(rawText[at])) {
            return false; // 4 or more digits
        }
        if (!isAllowedMarkerBoundary(rawText[at])) {
            return false; // alphanumeric suffix such as "Câu 1a" or "Câu 10x"
        }
    }
    number = parsed;
    return true;
}

/// Detects an option line from the RAW text (whitespace stripped only): the
/// first character must be A-D case-insensitive and the second character '.',
/// so "C.F" and "B.O" count while "câu 1." (second character is the multi-byte
/// 'â') and "a" (figure label, no period) do not.
bool parseOptionLetter(const std::string& rawText, char& letter)
{
    std::string stripped;
    stripped.reserve(rawText.size());
    for (char character : rawText) {
        if (isAsciiWhitespace(character)) {
            continue;
        }
        stripped.push_back(character);
    }
    if (stripped.size() < 2 || stripped[1] != '.') {
        return false;
    }
    char upper = stripped[0];
    if (upper >= 'a' && upper <= 'z') {
        upper = static_cast<char>(upper - 'a' + 'A');
    }
    if (upper >= 'A' && upper <= 'D') {
        letter = upper;
        return true;
    }
    return false;
}

std::string optionLettersToString(bool present[kOptionCount])
{
    std::string result;
    for (int index = 0; index < kOptionCount; ++index) {
        if (present[index]) {
            if (!result.empty()) {
                result += ", ";
            }
            result += kOptionLetters[index];
        }
    }
    return result;
}

ExamLayout fail(ExamLayoutError& error, ExamLayoutErrorCode code, std::string message)
{
    error.code = code;
    error.message = std::move(message);
    return ExamLayout{};
}

} // namespace

ExamLayout reconstructExamLayout(const std::vector<PageTextLine>& lines,
                                 ExamLayoutError& error)
{
    error = ExamLayoutError{};

    struct Marker {
        std::size_t lineIndex = 0;
        int number = 0;
        cv::Rect box;
    };
    struct OptionLine {
        std::size_t lineIndex = 0;
        char letter = 0;
        cv::Rect box;
        std::string text;
    };

    std::vector<Marker> markers;
    std::vector<OptionLine> optionLines;
    for (std::size_t lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
        const PageTextLine& line = lines[lineIndex];
        int number = 0;
        if (parseQuestionMarker(line.text, number)) {
            markers.push_back(Marker{lineIndex, number, line.box});
            continue;
        }
        char letter = 0;
        if (parseOptionLetter(line.text, letter)) {
            optionLines.push_back(OptionLine{lineIndex, letter, line.box, line.text});
        }
        // Every other line (wrapped stems, figure labels, prose referencing
        // other questions, garbage) carries no layout meaning and is ignored.
    }

    if (markers.empty()) {
        return fail(error, ExamLayoutErrorCode::NoQuestions,
                    "no \"Câu N\" question marker was found on the page");
    }

    // Question numbers must be positive and strictly ascending by 1. The
    // first marker may be any N >= 1 (continuation pages start mid-exam).
    if (markers.front().number < 1) {
        return fail(error, ExamLayoutErrorCode::NonSequentialQuestions,
                    "question numbering must start at Câu 1 or higher, found Câu "
                        + std::to_string(markers.front().number));
    }
    for (std::size_t index = 1; index < markers.size(); ++index) {
        const int previous = markers[index - 1].number;
        const int current = markers[index].number;
        if (current != previous + 1) {
            return fail(error, ExamLayoutErrorCode::NonSequentialQuestions,
                        "question numbers are not sequential: after Câu "
                            + std::to_string(previous) + " found Câu "
                            + std::to_string(current) + " (expected Câu "
                            + std::to_string(previous + 1) + ")");
        }
    }

    // Assign each option line to the last marker before it in line order.
    // Marker lines are excluded from option detection above, so every option
    // line's index differs from every marker's index.
    std::vector<std::vector<OptionLine>> buckets(markers.size());
    for (const OptionLine& option : optionLines) {
        if (option.lineIndex < markers.front().lineIndex) {
            return fail(error, ExamLayoutErrorCode::AmbiguousOptions,
                        "option line " + std::to_string(option.lineIndex)
                            + " appears before the first question marker (Câu "
                            + std::to_string(markers.front().number) + "): \""
                            + option.text + "\"");
        }
        // Largest k with markers[k].lineIndex < option.lineIndex.
        std::size_t owner = 0;
        for (std::size_t k = 1; k < markers.size(); ++k) {
            if (markers[k].lineIndex < option.lineIndex) {
                owner = k;
            } else {
                break;
            }
        }
        buckets[owner].push_back(option);
    }

    ExamLayout layout;
    for (std::size_t k = 0; k < markers.size(); ++k) {
        const Marker& marker = markers[k];
        const bool isLast = k + 1 == markers.size();

        bool present[kOptionCount] = {false, false, false, false};
        const OptionLine* byLetter[kOptionCount] = {nullptr, nullptr, nullptr, nullptr};
        for (const OptionLine& option : buckets[k]) {
            const int index = static_cast<int>(option.letter) - static_cast<int>('A');
            if (present[index]) {
                return fail(error, ExamLayoutErrorCode::AmbiguousOptions,
                            "Câu " + std::to_string(marker.number)
                                + " has a duplicated option letter "
                                + option.letter);
            }
            if (option.box.y < marker.box.y) {
                return fail(error, ExamLayoutErrorCode::AmbiguousOptions,
                            "option " + std::string(1, option.letter) + " of Câu "
                                + std::to_string(marker.number)
                                + " lies above its question marker");
            }
            present[index] = true;
            byLetter[index] = &option;
        }

        ExamQuestionLayout question;
        question.number = marker.number;
        question.box = marker.box;
        for (int index = 0; index < kOptionCount; ++index) {
            if (byLetter[index] != nullptr) {
                const OptionLine& option = *byLetter[index];
                ExamOptionLayout layoutOption;
                layoutOption.letter = option.letter;
                layoutOption.box = option.box;
                layoutOption.text = option.text;
                question.options.push_back(std::move(layoutOption));
            }
        }

        bool complete = true;
        for (int index = 0; index < kOptionCount; ++index) {
            complete = complete && present[index];
        }
        if (complete) {
            layout.questions.push_back(std::move(question));
        } else if (isLast) {
            // The page's last marker may continue on the next page: a strict
            // subset of A-D (no duplicates, all below the marker) is the
            // trailing question, not an error.
            layout.hasTrailingQuestion = true;
            layout.trailing = std::move(question);
        } else {
            bool missing[kOptionCount] = {false, false, false, false};
            for (int index = 0; index < kOptionCount; ++index) {
                missing[index] = !present[index];
            }
            return fail(error, ExamLayoutErrorCode::MissingOptions,
                        "Câu " + std::to_string(marker.number)
                            + " is missing option(s) " + optionLettersToString(missing));
        }
    }

    return layout;
}

} // namespace exam_scanner::recognition
