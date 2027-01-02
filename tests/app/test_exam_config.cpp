// Tests for the interim JSON exam-configuration loader (app/exam_config.hpp).
//
// The demo configuration path is passed as argv[1] by CTest so the suite
// reads the checked-in configs/demo-12q-101.json regardless of the
// working directory.

#include <exam_config.hpp>

#include "TestMacros.hpp"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

namespace {

using exam_scanner::app::ExamConfig;
using exam_scanner::app::ExamConfigError;
using exam_scanner::app::loadExamConfig;

constexpr double kPageAspectRatio = 0.7069550171049096;
constexpr double kExpectedRadiusX = 0.0120968;
constexpr double kExpectedRadiusY = kExpectedRadiusX * kPageAspectRatio;
constexpr double kRadiusTolerance = 1e-5;
constexpr double kCalibrationRadiusX = 0.0080645;

QString gConfigPath;

bool writeTextFile(const QString& path, const QByteArray& content)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const bool written = file.write(content) == content.size();
    file.close();
    return written;
}

// A schema-valid-enough JSON config whose layout is missing "questions".
const char* const kBrokenConfigJson = R"json({
  "examCode": "101",
  "optionCount": 4,
  "pageAspectRatio": 0.7069550171049096,
  "answers": { "1": "A" },
  "layout": {
    "studentInfoBoxes": [],
    "calibrationMarks": [
      { "center": [0.055, 0.045], "radius": 0.0080645 },
      { "center": [0.945, 0.045], "radius": 0.0080645 },
      { "center": [0.945, 0.955], "radius": 0.0080645 },
      { "center": [0.055, 0.955], "radius": 0.0080645 }
    ]
  }
})json";

// A minimal but fully valid one-question config; the incompatibility
// cases below mutate single fields of it.
const char* const kTinyConfigJson = R"json({
  "examCode": "X",
  "optionCount": 4,
  "pageAspectRatio": 0.7069,
  "answers": { "1": "A" },
  "layout": {
    "studentInfoBoxes": [],
    "calibrationMarks": [
      { "center": [0.05, 0.05], "radius": 0.008 },
      { "center": [0.95, 0.05], "radius": 0.008 },
      { "center": [0.95, 0.95], "radius": 0.008 },
      { "center": [0.05, 0.95], "radius": 0.008 }
    ],
    "questions": [
      { "number": 1, "options": [
        { "center": [0.20, 0.5], "radius": 0.012 },
        { "center": [0.27, 0.5], "radius": 0.012 },
        { "center": [0.34, 0.5], "radius": 0.012 },
        { "center": [0.41, 0.5], "radius": 0.012 }
      ] }
    ]
  }
})json";

// A valid two-question config: the lowercase-answer cases below need two
// questions because the tiny config only carries one.
const char* const kTwoQuestionConfigJson = R"json({
  "examCode": "X",
  "optionCount": 4,
  "pageAspectRatio": 0.7069,
  "answers": { "1": "A" },
  "layout": {
    "studentInfoBoxes": [],
    "calibrationMarks": [
      { "center": [0.05, 0.05], "radius": 0.008 },
      { "center": [0.95, 0.05], "radius": 0.008 },
      { "center": [0.95, 0.95], "radius": 0.008 },
      { "center": [0.05, 0.95], "radius": 0.008 }
    ],
    "questions": [
      { "number": 1, "options": [
        { "center": [0.20, 0.4], "radius": 0.012 },
        { "center": [0.27, 0.4], "radius": 0.012 },
        { "center": [0.34, 0.4], "radius": 0.012 },
        { "center": [0.41, 0.4], "radius": 0.012 }
      ] },
      { "number": 2, "options": [
        { "center": [0.20, 0.6], "radius": 0.012 },
        { "center": [0.27, 0.6], "radius": 0.012 },
        { "center": [0.34, 0.6], "radius": 0.012 },
        { "center": [0.41, 0.6], "radius": 0.012 }
      ] }
    ]
  }
})json";

/// `json` with the contents of its "answers" object replaced by `inner`
/// (e.g. `\"1\": \"A\", \"2\": \"B\"`).
std::string configWithAnswers(const char* json, const char* inner)
{
    std::string replaced(json);
    const std::string marker = "\"answers\": { \"1\": \"A\" }";
    const auto position = replaced.find(marker);
    if (position == std::string::npos) {
        return std::string();
    }
    replaced.replace(position, marker.size(),
                     std::string("\"answers\": { ") + inner + " }");
    return replaced;
}

/// The tiny config with the contents of the "answers" object replaced by
/// `inner` (e.g. `\"1\": \"A\", \"2\": \"B\"`).
std::string tinyConfigWithAnswers(const char* inner)
{
    return configWithAnswers(kTinyConfigJson, inner);
}

} // namespace

EXAM_TEST_CASE(demoConfigLoadsAndValidates)
{
    EXPECT_TRUE(!gConfigPath.isEmpty());

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(gConfigPath, error);
    EXPECT_TRUE(loaded.has_value());
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(error.message.empty());
    if (!loaded) {
        return;
    }
    const ExamConfig& config = *loaded;

    EXPECT_EQ(config.key.examCode, std::string("101"));
    EXPECT_EQ(config.layout.examCode, std::string("101"));
    EXPECT_EQ(config.key.optionCount, 4);
    EXPECT_EQ(static_cast<int>(config.key.entries.size()), 12);
    EXPECT_EQ(static_cast<int>(config.layout.questions.size()), 12);
    EXPECT_EQ(static_cast<int>(config.key.entries.size()),
              static_cast<int>(config.layout.questions.size()));

    // Answer entries are sorted by numeric question number (JSON object
    // keys have no meaningful order).
    EXPECT_EQ(config.key.entries.front().number, 1);
    EXPECT_EQ(config.key.entries.back().number, 12);
    EXPECT_EQ(static_cast<int>(config.key.entries.front().correctAnswers.size()), 1);
    EXPECT_EQ(config.key.entries.front().correctAnswers.front(), std::string("A"));
    EXPECT_EQ(config.key.entries.back().correctAnswers.front(), std::string("D"));

    // The layout questions keep their order and every bubble center lies
    // inside the normalized page; radius is radiusX and radiusY is
    // derived from the page aspect ratio.
    for (int i = 0; i < static_cast<int>(config.layout.questions.size()); ++i) {
        const exam_scanner::imaging::QuestionRegion& question = config.layout.questions[static_cast<std::size_t>(i)];
        EXPECT_EQ(question.questionNumber, i + 1);
        EXPECT_EQ(static_cast<int>(question.options.size()), 4);
        for (const exam_scanner::imaging::BubbleRegion& bubble : question.options) {
            EXPECT_TRUE(bubble.center.x >= 0.0 && bubble.center.x <= 1.0);
            EXPECT_TRUE(bubble.center.y >= 0.0 && bubble.center.y <= 1.0);
            EXPECT_TRUE(std::fabs(bubble.radiusX - kExpectedRadiusX) <= kRadiusTolerance);
            EXPECT_TRUE(std::fabs(bubble.radiusY - kExpectedRadiusY) <= kRadiusTolerance);
        }
    }

    // Calibration marks: radius is radiusX and radiusY scales with the
    // page aspect ratio as well.
    for (const exam_scanner::imaging::CalibrationMark& mark : config.layout.calibrationMarks) {
        EXPECT_TRUE(mark.center.x >= 0.0 && mark.center.x <= 1.0);
        EXPECT_TRUE(mark.center.y >= 0.0 && mark.center.y <= 1.0);
        EXPECT_TRUE(std::fabs(mark.radiusX - kCalibrationRadiusX) <= kRadiusTolerance);
        EXPECT_TRUE(std::fabs(mark.radiusY - kCalibrationRadiusX * kPageAspectRatio)
                    <= kRadiusTolerance);
    }
}

EXAM_TEST_CASE(brokenConfigMissingQuestionsIsRejected)
{
    QTemporaryDir dir;
    EXPECT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("broken.json"));
    EXPECT_TRUE(writeTextFile(path, QByteArray(kBrokenConfigJson)));

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(path, error);

    EXPECT_TRUE(!loaded.has_value());
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(malformedJsonIsRejected)
{
    QTemporaryDir dir;
    EXPECT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("malformed.json"));
    EXPECT_TRUE(writeTextFile(path, QByteArray("{ not json")));

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(path, error);

    EXPECT_TRUE(!loaded.has_value());
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(tinyValidConfigLoads)
{
    QTemporaryDir dir;
    EXPECT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("tiny.json"));
    EXPECT_TRUE(writeTextFile(path, QByteArray(kTinyConfigJson)));

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(path, error);
    EXPECT_TRUE(loaded.has_value());
    EXPECT_TRUE(error.ok());
}

EXAM_TEST_CASE(answerKeyQuestionCountMismatchIsRejected)
{
    // The key grades two questions but the sheet has one: the loader
    // must reject the pair (the ScanSession constructor would otherwise
    // reject it at pipeline time, leaving the UI showing the new exam).
    const std::string json = tinyConfigWithAnswers("\"1\": \"A\", \"2\": \"B\"");
    EXPECT_TRUE(!json.empty());
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("count_mismatch.json"));
    EXPECT_TRUE(writeTextFile(path, QByteArray(json.c_str())));

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(path, error);

    EXPECT_TRUE(!loaded.has_value());
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(answerKeyOptionCountMismatchIsRejected)
{
    std::string json(kTinyConfigJson);
    const std::string marker = "\"optionCount\": 4";
    const auto position = json.find(marker);
    EXPECT_TRUE(position != std::string::npos);
    json.replace(position, marker.size(), "\"optionCount\": 6");
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("option_mismatch.json"));
    EXPECT_TRUE(writeTextFile(path, QByteArray(json.c_str())));

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(path, error);

    EXPECT_TRUE(!loaded.has_value());
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(answerOutsideLayoutOptionsIsRejected)
{
    const std::string json = tinyConfigWithAnswers("\"1\": \"Z\"");
    EXPECT_TRUE(!json.empty());
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("out_of_range.json"));
    EXPECT_TRUE(writeTextFile(path, QByteArray(json.c_str())));

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(path, error);

    EXPECT_TRUE(!loaded.has_value());
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

/// Regression: core::validateAnswerKey accepts lowercase answer letters
/// and normalizes them, so the loader must accept them too. It used to
/// keep the raw characters and then reject 'a' as outside the options.
/// The loaded key is stored normalized to uppercase.
EXAM_TEST_CASE(lowercaseAnswerLettersLoadNormalized)
{
    const std::string json =
        configWithAnswers(kTwoQuestionConfigJson, "\"1\": \"a\", \"2\": \"b, d\"");
    EXPECT_TRUE(!json.empty());
    QTemporaryDir dir;
    EXPECT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("lowercase_answers.json"));
    EXPECT_TRUE(writeTextFile(path, QByteArray(json.c_str())));

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(path, error);
    EXPECT_TRUE(loaded.has_value());
    EXPECT_TRUE(error.ok());
    if (!loaded) {
        return;
    }
    EXPECT_EQ(static_cast<int>(loaded->key.entries.size()), 2);
    EXPECT_EQ(static_cast<int>(loaded->key.entries[0].correctAnswers.size()), 1);
    EXPECT_EQ(loaded->key.entries[0].correctAnswers[0], std::string("A"));
    EXPECT_EQ(static_cast<int>(loaded->key.entries[1].correctAnswers.size()), 2);
    EXPECT_EQ(loaded->key.entries[1].correctAnswers[0], std::string("B"));
    EXPECT_EQ(loaded->key.entries[1].correctAnswers[1], std::string("D"));
}

/// The case-insensitive compatibility check must still reject a letter
/// for which the layout has no option.
EXAM_TEST_CASE(lowercaseAnswerOutsideLayoutOptionsIsRejected)
{
    const std::string json =
        configWithAnswers(kTwoQuestionConfigJson, "\"1\": \"A\", \"2\": \"z\"");
    EXPECT_TRUE(!json.empty());
    QTemporaryDir dir;
    EXPECT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("lowercase_out_of_range.json"));
    EXPECT_TRUE(writeTextFile(path, QByteArray(json.c_str())));

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(path, error);

    EXPECT_TRUE(!loaded.has_value());
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(nonexistentPathFailsCleanly)
{
    const QString path =
        QDir::temp().filePath(QStringLiteral("exam_scanner_missing_config_file.json"));
    QFile::remove(path);

    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(path, error);

    EXPECT_TRUE(!loaded.has_value());
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: test_app_config <path-to-demo-config.json>\n");
        return EXIT_FAILURE;
    }
    gConfigPath = QString::fromLocal8Bit(argv[1]);
    return ::exam_scanner::test::runAllTests();
}
