// Unit tests for the exam layout reconstruction (M8 E3): locates the "Câu N"
// question markers and the A.-D. option lines of a recognized exam page and
// rejects any structural anomaly (the project's never-guess rule).
//
// Model-free: synthetic PageTextLine vectors with plausible boxes exercise
// every accepted layout and every rejection rule.

#include <exam_scanner/recognition/exam_layout.hpp>

#include "TestMacros.hpp"

#include <opencv2/core.hpp>

#include <cstddef>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using exam_scanner::recognition::ExamLayout;
using exam_scanner::recognition::ExamLayoutError;
using exam_scanner::recognition::ExamLayoutErrorCode;
using exam_scanner::recognition::ExamOptionLayout;
using exam_scanner::recognition::ExamQuestionLayout;
using exam_scanner::recognition::PageTextLine;
using exam_scanner::recognition::reconstructExamLayout;

namespace {

constexpr int kLineWidth = 1200;
constexpr int kLineHeight = 50;
constexpr int kRowPitch = 55;
constexpr int kLeftX = 20;
constexpr int kRightX = 620;

/// Builds synthetic PageTextLine vectors with plausible boxes: 1200 px wide,
/// 50 px tall lines whose rows advance by 55 px.
class PageLines {
public:
    /// Adds a line on a new row and advances to the next row.
    void row(const std::string& text, int x = kLeftX)
    {
        add(text, x, cursorY_);
        cursorY_ += kRowPitch;
    }

    /// Adds two lines side by side on the current row (table layout: the
    /// pair shares a y, reading order is left then right) and advances.
    void pair(const std::string& left, const std::string& right)
    {
        add(left, kLeftX, cursorY_);
        add(right, kRightX, cursorY_);
        cursorY_ += kRowPitch;
    }

    /// Adds a line at an explicit position without moving the cursor.
    void at(const std::string& text, int x, int y)
    {
        add(text, x, y);
    }

    /// The y the next row()/pair() will use.
    int cursorY() const { return cursorY_; }

    const std::vector<PageTextLine>& lines() const { return lines_; }

private:
    void add(const std::string& text, int x, int y)
    {
        PageTextLine line;
        line.box = cv::Rect(x, y, kLineWidth, kLineHeight);
        line.text = text;
        line.confidence = 0.85;
        lines_.push_back(std::move(line));
    }

    std::vector<PageTextLine> lines_;
    int cursorY_ = 100;
};

/// Adds a marker line followed by one complete A-D option set (one per row).
void addCompleteQuestion(PageLines& page, const std::string& marker)
{
    page.row(marker);
    page.row("A. option a");
    page.row("B. option b");
    page.row("C. option c");
    page.row("D. option d");
}

bool sameRect(const cv::Rect& actual, const cv::Rect& expected)
{
    return actual.x == expected.x && actual.y == expected.y && actual.width == expected.width
        && actual.height == expected.height;
}

bool containsText(const std::string& haystack, const std::string& needle)
{
    return haystack.find(needle) != std::string::npos;
}

/// Checks that `question` is complete A-D in letter order with the given
/// recognized option texts.
void expectCompleteQuestion(const ExamQuestionLayout& question, int number,
                            const std::vector<std::string>& texts)
{
    EXPECT_EQ(question.number, number);
    EXPECT_TRUE(question.options.size() == 4);
    if (question.options.size() != 4 || texts.size() != 4) {
        return;
    }
    const char letters[] = {'A', 'B', 'C', 'D'};
    for (std::size_t index = 0; index < 4; ++index) {
        EXPECT_EQ(question.options[index].letter, letters[index]);
        EXPECT_TRUE(question.options[index].text == texts[index]);
    }
}

} // namespace

// 1. Empty input (and a page with no marker at all) is rejected.
EXAM_TEST_CASE(rejectsPageWithoutQuestionMarkers)
{
    const std::vector<PageTextLine> noLines;
    ExamLayoutError emptyError;
    const ExamLayout emptyLayout = reconstructExamLayout(noLines, emptyError);
    EXPECT_TRUE(!emptyError.ok());
    EXPECT_TRUE(emptyError.code == ExamLayoutErrorCode::NoQuestions);
    EXPECT_TRUE(!emptyError.message.empty());
    EXPECT_TRUE(emptyLayout.questions.empty());
    EXPECT_TRUE(!emptyLayout.hasTrailingQuestion);

    PageLines noise;
    noise.row("PHẦN TRẮC NGHIỆM (5 điểm)");
    noise.row("a");
    noise.row("11");
    noise.row("A. 2."); // an option line without any marker cannot be placed
    ExamLayoutError noiseError;
    const ExamLayout noiseLayout = reconstructExamLayout(noise.lines(), noiseError);
    EXPECT_TRUE(noiseError.code == ExamLayoutErrorCode::NoQuestions);
    EXPECT_TRUE(noiseLayout.questions.empty());
}

// 2. Well-formed three-question page: multi-line stems, side-by-side option
// pairs, noise lines between markers, non-reading-order options.
EXAM_TEST_CASE(parsesWellFormedThreeQuestionPage)
{
    PageLines page;
    // Câu 1: wrapped stem on two lines, then two side-by-side option rows.
    const int q1MarkerY = page.cursorY();
    page.row("Câu 1. Số electron tối đa trong phân lớp p là");
    page.row("và một dòng nối tiếp của đề bài");
    const int q1FirstOptionRowY = page.cursorY();
    page.pair("A. 2.", "B. 6.");
    const int q1SecondOptionRowY = page.cursorY();
    page.pair("C. 14.", "D. 10.");

    // Câu 2: side-by-side options whose reading order is not A,B,C,D, and
    // figure labels that must be ignored (no period, so not options).
    const int q2MarkerY = page.cursorY();
    page.row("Câu 2. Hình vẽ nào sau đây mô tả đúng nguyên lý Pauli?");
    page.row("a");
    page.row("11");
    page.pair("D. c và d.", "C. a và b.");
    page.pair("B. A.", "A. b.");

    // Câu 3: wrapped stem, one option per row, trailing page text ignored.
    page.row("Câu 3. Trong bảng tuần hoàn các nguyên tố,");
    page.row("số chu kì nhỏ và chu kì lớn lần lượt là");
    page.row("A. 4 và 4.");
    page.row("B. 4 và 3.");
    page.row("C. 3 và 4.");
    page.row("D. 3 và 3.");
    page.row("HẾT");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);

    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(!layout.hasTrailingQuestion);
    EXPECT_TRUE(layout.questions.size() == 3);
    if (!error.ok() || layout.questions.size() != 3) {
        return;
    }

    expectCompleteQuestion(layout.questions[0], 1, {"A. 2.", "B. 6.", "C. 14.", "D. 10."});
    expectCompleteQuestion(layout.questions[1], 2,
                           {"A. b.", "B. A.", "C. a và b.", "D. c và d."});
    expectCompleteQuestion(layout.questions[2], 3,
                           {"A. 4 và 4.", "B. 4 và 3.", "C. 3 và 4.", "D. 3 và 3."});

    // Marker boxes are the marker line's box.
    EXPECT_TRUE(sameRect(layout.questions[0].box,
                         cv::Rect(kLeftX, q1MarkerY, kLineWidth, kLineHeight)));
    EXPECT_TRUE(sameRect(layout.questions[1].box,
                         cv::Rect(kLeftX, q2MarkerY, kLineWidth, kLineHeight)));

    // Option boxes are their own lines' boxes: side-by-side pairs share y.
    const ExamQuestionLayout& q1 = layout.questions[0];
    EXPECT_TRUE(sameRect(q1.options[0].box,
                         cv::Rect(kLeftX, q1FirstOptionRowY, kLineWidth, kLineHeight)));
    EXPECT_TRUE(sameRect(q1.options[1].box,
                         cv::Rect(kRightX, q1FirstOptionRowY, kLineWidth, kLineHeight)));
    EXPECT_TRUE(sameRect(q1.options[2].box,
                         cv::Rect(kLeftX, q1SecondOptionRowY, kLineWidth, kLineHeight)));
    EXPECT_TRUE(sameRect(q1.options[3].box,
                         cv::Rect(kRightX, q1SecondOptionRowY, kLineWidth, kLineHeight)));
    EXPECT_TRUE(q1.options[0].box.y == q1.options[1].box.y);
    EXPECT_TRUE(q1.options[2].box.y == q1.options[3].box.y);

    // Q2 options were read out of letter order: A is the right cell of the
    // lower row and D the left cell of the upper row.
    const ExamQuestionLayout& q2 = layout.questions[1];
    EXPECT_TRUE(q2.options[0].box.x == kRightX);
    EXPECT_TRUE(q2.options[3].box.x == kLeftX);
    EXPECT_TRUE(q2.options[3].box.y < q2.options[0].box.y);
}

// 3. A continuation page starts mid-exam: the first marker need not be 1.
EXAM_TEST_CASE(acceptsContinuationPageStartingMidExam)
{
    PageLines page;
    addCompleteQuestion(page, "Câu 9. Tiếp theo trang trước");
    addCompleteQuestion(page, "Câu 10. Câu cuối của đề");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(!layout.hasTrailingQuestion);
    EXPECT_TRUE(layout.questions.size() == 2);
    if (!error.ok() || layout.questions.size() != 2) {
        return;
    }
    const std::vector<std::string> texts = {"A. option a", "B. option b", "C. option c",
                                            "D. option d"};
    expectCompleteQuestion(layout.questions[0], 9, texts);
    expectCompleteQuestion(layout.questions[1], 10, texts);
}

// 4. Numbering gap (1, 2, 4) is rejected.
EXAM_TEST_CASE(rejectsNumberingGap)
{
    PageLines page;
    addCompleteQuestion(page, "Câu 1. Một");
    addCompleteQuestion(page, "Câu 2. Hai");
    addCompleteQuestion(page, "Câu 4. Bốn");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(error.code == ExamLayoutErrorCode::NonSequentialQuestions);
    EXPECT_TRUE(containsText(error.message, "2"));
    EXPECT_TRUE(containsText(error.message, "4"));
    EXPECT_TRUE(layout.questions.empty());
}

// 5. Duplicate question number (1, 2, 2) is rejected.
EXAM_TEST_CASE(rejectsDuplicateQuestionNumber)
{
    PageLines page;
    addCompleteQuestion(page, "Câu 1. Một");
    addCompleteQuestion(page, "Câu 2. Hai");
    addCompleteQuestion(page, "Câu 2. Hai lần nữa");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(error.code == ExamLayoutErrorCode::NonSequentialQuestions);
    EXPECT_TRUE(containsText(error.message, "2"));
    EXPECT_TRUE(layout.questions.empty());
}

// 6. Descending question number (2, 1) is rejected.
EXAM_TEST_CASE(rejectsDescendingQuestionNumber)
{
    PageLines page;
    addCompleteQuestion(page, "Câu 2. Hai");
    addCompleteQuestion(page, "Câu 1. Một");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(error.code == ExamLayoutErrorCode::NonSequentialQuestions);
    EXPECT_TRUE(containsText(error.message, "2"));
    EXPECT_TRUE(containsText(error.message, "1"));
    EXPECT_TRUE(layout.questions.empty());
}

// 7. A mid-page question missing option D is rejected (only the page's last
// question may be incomplete).
EXAM_TEST_CASE(rejectsMidPageQuestionMissingOption)
{
    PageLines page;
    addCompleteQuestion(page, "Câu 1. Một");
    page.row("Câu 2. Hai");
    page.row("A. option a");
    page.row("B. option b");
    page.row("C. option c");
    addCompleteQuestion(page, "Câu 3. Ba");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(error.code == ExamLayoutErrorCode::MissingOptions);
    EXPECT_TRUE(containsText(error.message, "2"));
    EXPECT_TRUE(containsText(error.message, "D"));
    EXPECT_TRUE(layout.questions.empty());
}

// 8. A duplicated option letter inside a complete question is rejected.
EXAM_TEST_CASE(rejectsDuplicatedOptionLetter)
{
    PageLines page;
    page.row("Câu 1. Một");
    page.row("A. option a");
    page.row("B. option b");
    page.row("C. option c");
    page.row("D. option d");
    page.row("A. second option a");
    addCompleteQuestion(page, "Câu 2. Hai");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(error.code == ExamLayoutErrorCode::AmbiguousOptions);
    EXPECT_TRUE(containsText(error.message, "1"));
    EXPECT_TRUE(containsText(error.message, "A"));
    EXPECT_TRUE(layout.questions.empty());
}

// 9. An option line before the first question marker is rejected.
EXAM_TEST_CASE(rejectsOptionBeforeFirstMarker)
{
    PageLines page;
    page.row("A. option before any question");
    addCompleteQuestion(page, "Câu 1. Một");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(error.code == ExamLayoutErrorCode::AmbiguousOptions);
    EXPECT_TRUE(containsText(error.message, "before"));
    EXPECT_TRUE(layout.questions.empty());
}

// 10. The page's last marker with only A and B is a valid trailing question.
EXAM_TEST_CASE(acceptsTrailingQuestionWithPartialOptions)
{
    PageLines page;
    addCompleteQuestion(page, "Câu 1. Một");
    const int trailingMarkerY = page.cursorY();
    page.row("Câu 2. Bắt đầu câu hỏi cuối trang");
    const int firstOptionY = page.cursorY();
    page.row("A. option a");
    page.row("B. option b");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(layout.hasTrailingQuestion);
    EXPECT_TRUE(layout.questions.size() == 1);
    if (!error.ok()) {
        return;
    }
    if (layout.questions.size() == 1) {
        expectCompleteQuestion(layout.questions[0], 1,
                               {"A. option a", "B. option b", "C. option c",
                                "D. option d"});
    }

    EXPECT_EQ(layout.trailing.number, 2);
    EXPECT_TRUE(sameRect(layout.trailing.box,
                         cv::Rect(kLeftX, trailingMarkerY, kLineWidth, kLineHeight)));
    EXPECT_TRUE(layout.trailing.options.size() == 2);
    if (layout.trailing.options.size() == 2) {
        EXPECT_EQ(layout.trailing.options[0].letter, 'A');
        EXPECT_EQ(layout.trailing.options[1].letter, 'B');
        EXPECT_TRUE(layout.trailing.options[0].text == "A. option a");
        EXPECT_TRUE(layout.trailing.options[1].text == "B. option b");
        EXPECT_TRUE(sameRect(layout.trailing.options[0].box,
                             cv::Rect(kLeftX, firstOptionY, kLineWidth, kLineHeight)));
        EXPECT_TRUE(sameRect(layout.trailing.options[1].box,
                             cv::Rect(kLeftX, firstOptionY + kRowPitch, kLineWidth,
                                      kLineHeight)));
    }
}

// 11. A duplicated letter on the trailing question is still an error: the
// trailing allowance does not license ambiguity.
EXAM_TEST_CASE(rejectsDuplicatedTrailingOptionLetter)
{
    PageLines page;
    addCompleteQuestion(page, "Câu 1. Một");
    page.row("Câu 2. Hai");
    page.row("A. option a");
    page.row("B. option b");
    page.row("A. duplicated option a");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(error.code == ExamLayoutErrorCode::AmbiguousOptions);
    EXPECT_TRUE(containsText(error.message, "2"));
    EXPECT_TRUE(containsText(error.message, "A"));
    EXPECT_TRUE(layout.questions.empty());
    EXPECT_TRUE(!layout.hasTrailingQuestion);
}

// 12. Marker parse tolerance: punctuation/case variance and the anchored
// number boundary ("Câu 1" must not absorb "Câu 10").
EXAM_TEST_CASE(parsesTenQuestionsWithMarkerVariance)
{
    const std::vector<std::string> markers = {
        "Câu 1. Nicotine có trong thuốc lá",
        "Câu 2, Số electron tối đa trong phân lớp p là",
        "câu 3. Hình vẽ nào sau đây mô tả đúng nguyên lý Pauli?",
        "câu 4. Trong bảng tuần hoàn các nguyên tố",
        "Câu 5 Liên kết hóa học trong NaCl được hình thành là do",
        "Câu 6, Trong một nhóm A, trừ nhóm VIIIA",
        "Câu 7. Nguyên tố phi kim có độ âm điện lớn nhất",
        "Câu 8. Để đạt quy tắc octet",
        "Câu 9. Tiếp theo trang trước",
        "Câu 10 Câu cuối của đề",
    };

    PageLines page;
    for (const std::string& marker : markers) {
        addCompleteQuestion(page, marker);
    }

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(!layout.hasTrailingQuestion);
    EXPECT_TRUE(layout.questions.size() == 10);
    if (!error.ok() || layout.questions.size() != 10) {
        return;
    }
    const std::vector<std::string> texts = {"A. option a", "B. option b", "C. option c",
                                            "D. option d"};
    for (std::size_t index = 0; index < layout.questions.size(); ++index) {
        expectCompleteQuestion(layout.questions[index], static_cast<int>(index) + 1, texts);
    }
}

// 13. Short option crops that lost their trailing punctuation ("C.F", "B.O")
// still parse as options because the letter and the '.' are intact.
EXAM_TEST_CASE(parsesPunctuationTrimmedOptions)
{
    PageLines page;
    page.row("Câu 7. Nguyên tố phi kim có độ âm điện lớn nhất trong bảng tuần hoàn là");
    page.row("A.I.");
    page.pair("B.O", "C.F");
    page.row("D.CI");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(!layout.hasTrailingQuestion);
    EXPECT_TRUE(layout.questions.size() == 1);
    if (!error.ok() || layout.questions.size() != 1) {
        return;
    }
    expectCompleteQuestion(layout.questions[0], 7, {"A.I.", "B.O", "C.F", "D.CI"});
}

// 14. Geometric sanity: an option whose box lies above its question marker's
// box is rejected, for a complete question and for the trailing question.
EXAM_TEST_CASE(rejectsOptionAboveItsQuestionMarker)
{
    PageLines complete;
    complete.row("Câu 1. Marker row");
    complete.row("A. option a");
    complete.row("B. option b");
    complete.row("C. option c");
    complete.at("D. option d", kLeftX, 50); // above the marker (marker y = 100)
    ExamLayoutError completeError;
    const ExamLayout completeLayout = reconstructExamLayout(complete.lines(), completeError);
    EXPECT_TRUE(!completeError.ok());
    EXPECT_TRUE(completeError.code == ExamLayoutErrorCode::AmbiguousOptions);
    EXPECT_TRUE(containsText(completeError.message, "1"));
    EXPECT_TRUE(containsText(completeError.message, "D"));
    EXPECT_TRUE(completeLayout.questions.empty());

    PageLines trailing;
    addCompleteQuestion(trailing, "Câu 1. Một");
    trailing.row("Câu 2. Hai");
    trailing.at("A. above the marker", kLeftX, 50); // marker 2 is far below y = 50
    ExamLayoutError trailingError;
    const ExamLayout trailingLayout = reconstructExamLayout(trailing.lines(), trailingError);
    EXPECT_TRUE(!trailingError.ok());
    EXPECT_TRUE(trailingError.code == ExamLayoutErrorCode::AmbiguousOptions);
    EXPECT_TRUE(containsText(trailingError.message, "2"));
    EXPECT_TRUE(containsText(trailingError.message, "A"));
    EXPECT_TRUE(trailingLayout.questions.empty());
    EXPECT_TRUE(!trailingLayout.hasTrailingQuestion);
}

// 15. Digit-leading stems must not shift the parsed question number
// ("Câu 1. 2 chất..." canonicalizes away the separator and must never
// become question 12).
EXAM_TEST_CASE(parsesMarkersWithDigitLeadingStems)
{
    PageLines page;
    page.row("Câu 1. 2 chất sau đây phản ứng được với nhau là");
    page.row("A. option a");
    page.row("B. option b");
    page.row("C. option c");
    page.row("D. option d");
    page.row("Câu 2. 0,25 mol potassium hidroxit ...");
    page.row("A. option a");
    page.row("B. option b");
    page.row("C. option c");
    page.row("D. option d");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(!layout.hasTrailingQuestion);
    EXPECT_TRUE(layout.questions.size() == 2);
    if (!error.ok() || layout.questions.size() != 2) {
        return;
    }
    EXPECT_EQ(layout.questions[0].number, 1);
    EXPECT_EQ(layout.questions[1].number, 2);
}

// 16. Malformed markers are rejected, not guessed: alphanumeric suffixes,
// leading zeros, wrong diacritics and malformed number tokens.
EXAM_TEST_CASE(rejectsMalformedMarkers)
{
    const std::string badMarkers[] = {
        "Câu 1a. alphanumeric suffix",
        "Câu 10x. alphanumeric suffix",
        "Câu 01. leading zero",
        "Cau 01. leading zero, no diacritic form",
        "Câu 1234. four digits",
        "Cau 1234. four digits, no diacritic form",
        "Cauu 1. malformed prefix",
        "Cau. 1. punctuation before the number",
        "Cầu 5. wrong diacritic",
        "cấu 5. wrong diacritic",
        "câu hỏi. no number",
    };
    for (const std::string& marker : badMarkers) {
        PageLines page;
        page.row(marker);
        page.row("A. option a");
        page.row("B. option b");
        page.row("C. option c");
        page.row("D. option d");
        ExamLayoutError error;
        const ExamLayout layout = reconstructExamLayout(page.lines(), error);
        if (error.ok() || error.code != ExamLayoutErrorCode::NoQuestions) {
            std::fprintf(stderr, "marker \"%s\" was not rejected (code %d, %zu questions)\n",
                         marker.c_str(), static_cast<int>(error.code),
                         layout.questions.size());
        }
        EXPECT_TRUE(!error.ok());
        EXPECT_TRUE(error.code == ExamLayoutErrorCode::NoQuestions);
        EXPECT_TRUE(layout.questions.empty());
    }
}

// 17. Uppercase "CÂU" (ASCII folding plus the "Â"->"â" fold) is a marker.
EXAM_TEST_CASE(acceptsUppercaseCircumflexMarker)
{
    PageLines page;
    page.row("CÂU 5. Marker viết hoa toàn bộ");
    page.row("A. option a");
    page.row("B. option b");
    page.row("C. option c");
    page.row("D. option d");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(layout.questions.size() == 1);
    if (!error.ok() || layout.questions.size() != 1) {
        return;
    }
    EXPECT_EQ(layout.questions[0].number, 5);
}

// 17b. The no-diacritic form "Cau N" is a marker: OCR measurably drops the
// circumflex on marker lines (the E2 fixture read "Cau 1."), and the anchor
// plus number token carry the meaning. Includes the no-space forms, whose
// prefix length (3 bytes for "cau" vs 4 for "câu") must not corrupt the
// digit parse ("Cau12" is question 12, not question 2).
EXAM_TEST_CASE(acceptsMissingDiacriticMarker)
{
    const std::string markers[] = {
        "Cau 1. Marker bị OCR mất dấu",
        "CAU 2. Entirely uppercase, still no diacritic",
        "Cau3. Single digit, no space either",
        "Câu 4. Circumflex form still works",
        "Câu 5. Two",
        "Câu 6. Three",
        "Câu 7. Four",
        "Câu 8. Five",
        "Câu 9. Six",
        "Cau10. Two digits, no space",
        "Cau11. Two digits, no space",
        "Cau12. Two digits, no space",
    };

    PageLines page;
    for (const std::string& marker : markers) {
        page.row(marker);
        page.row("A. option a");
        page.row("B. option b");
        page.row("C. option c");
        page.row("D. option d");
    }

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(layout.questions.size() == 12);
    if (!error.ok() || layout.questions.size() != 12) {
        return;
    }
    for (std::size_t index = 0; index < layout.questions.size(); ++index) {
        EXPECT_EQ(layout.questions[index].number, static_cast<int>(index) + 1);
    }
}

// 18. Prose references to other questions ("xem lại câu 2") are not markers:
// they must not create phantom questions or swallow option lines.
EXAM_TEST_CASE(ignoresMidLineQuestionReferences)
{
    PageLines page;
    page.row("Câu 1. Một");
    page.row("A. option a");
    page.row("B. Như câu 3 đã nêu ở trên"); // option text mentioning a question
    page.row("C. option c");
    page.row("D. option d");
    page.row("Gợi ý: xem lại câu 2 để trả lời"); // prose, not a marker

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(!layout.hasTrailingQuestion); // no phantom trailing Câu 2
    EXPECT_TRUE(layout.questions.size() == 1);
    if (!error.ok() || layout.questions.size() != 1) {
        return;
    }
    // The "B." option line was consumed as option B, not as a marker.
    EXPECT_TRUE(layout.questions[0].options.size() == 4);
    EXPECT_TRUE(layout.questions[0].options[1].text == "B. Như câu 3 đã nêu ở trên");
}

// 19. A line-start prose reference is a marker only when the number token is
// well-formed; "câu 2 tiếp theo..." IS line-start "câu" + digits + boundary,
// so it must be treated as a marker (and rejected by sequencing), proving
// the line-start anchor is the discriminator, not arbitrary text scanning.
EXAM_TEST_CASE(lineStartReferenceStillParsesAsMarker)
{
    PageLines page;
    addCompleteQuestion(page, "Câu 1. Một");
    page.row("câu 2 tiếp theo sẽ ở trang sau"); // line-start, valid token -> marker 2
    page.row("A. option a");
    page.row("B. option b");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    // Marker 2 is the last marker with a partial option subset: a trailing
    // question, not an error. The parser cannot know the line was prose.
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(layout.hasTrailingQuestion);
    EXPECT_TRUE(layout.questions.size() == 1);
    EXPECT_EQ(layout.trailing.number, 2);
}

// 20. The trailing subset may be empty: a marker at the very bottom of the
// page whose options all continue on the next page.
EXAM_TEST_CASE(acceptsZeroOptionTrailingQuestion)
{
    PageLines page;
    addCompleteQuestion(page, "Câu 1. Một");
    const int trailingMarkerY = page.cursorY();
    page.row("Câu 2. Câu hỏi cuối của trang");

    ExamLayoutError error;
    const ExamLayout layout = reconstructExamLayout(page.lines(), error);
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(layout.hasTrailingQuestion);
    EXPECT_TRUE(layout.questions.size() == 1);
    EXPECT_TRUE(layout.trailing.options.empty());
    EXPECT_EQ(layout.trailing.number, 2);
    EXPECT_TRUE(sameRect(layout.trailing.box,
                         cv::Rect(kLeftX, trailingMarkerY, kLineWidth, kLineHeight)));
}

int main()
{
    return exam_scanner::test::runAllTests();
}
