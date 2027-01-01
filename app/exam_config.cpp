#include "exam_config.hpp"

#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QString>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::app {
namespace {

std::optional<ExamConfig> fail(ExamConfigError& error, std::string message)
{
    error.message = std::move(message);
    return std::nullopt;
}

bool readNumber(const QJsonValue& value, double& out)
{
    if (!value.isDouble()) {
        return false;
    }
    out = value.toDouble();
    return std::isfinite(out);
}

bool readInteger(const QJsonValue& value, int& out)
{
    double number = 0.0;
    if (!readNumber(value, number)) {
        return false;
    }
    if (std::floor(number) != number
        || number < static_cast<double>(std::numeric_limits<int>::min())
        || number > static_cast<double>(std::numeric_limits<int>::max())) {
        return false;
    }
    out = static_cast<int>(number);
    return true;
}

bool readPoint(const QJsonValue& value, imaging::NormalizedPoint& out)
{
    if (!value.isArray()) {
        return false;
    }
    const QJsonArray array = value.toArray();
    if (array.size() != 2) {
        return false;
    }
    double x = 0.0;
    double y = 0.0;
    if (!readNumber(array.at(0), x) || !readNumber(array.at(1), y)) {
        return false;
    }
    out.x = x;
    out.y = y;
    return true;
}

bool readRect(const QJsonValue& value, imaging::NormalizedRect& out)
{
    if (!value.isArray()) {
        return false;
    }
    const QJsonArray array = value.toArray();
    if (array.size() != 4) {
        return false;
    }
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
    if (!readNumber(array.at(0), x) || !readNumber(array.at(1), y)
        || !readNumber(array.at(2), width) || !readNumber(array.at(3), height)) {
        return false;
    }
    out.x = x;
    out.y = y;
    out.width = width;
    out.height = height;
    return true;
}

/// Parses one bubble-like object: {"center": [x, y], "radius": r}.
/// `radius` is radiusX; radiusY is radiusX * pageAspectRatio.
bool readBubble(const QJsonValue& value, double pageAspectRatio,
                imaging::NormalizedPoint& center, double& radiusX, double& radiusY)
{
    if (!value.isObject()) {
        return false;
    }
    const QJsonObject object = value.toObject();
    if (!readPoint(object.value(QStringLiteral("center")), center)) {
        return false;
    }
    if (!readNumber(object.value(QStringLiteral("radius")), radiusX)) {
        return false;
    }
    radiusY = radiusX * pageAspectRatio;
    return std::isfinite(radiusY);
}

std::string withIndex(const std::string& prefix, qsizetype index)
{
    return prefix + std::to_string(static_cast<long long>(index));
}

} // namespace

std::optional<ExamConfig> loadExamConfig(const QString& filePath, ExamConfigError& error)
{
    error.message.clear();

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return fail(error, "cannot open exam config file: " + filePath.toStdString());
    }
    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return fail(error, "invalid JSON in exam config: "
                               + parseError.errorString().toStdString());
    }
    if (!document.isObject()) {
        return fail(error, "exam config root must be a JSON object");
    }
    const QJsonObject root = document.object();

    const QJsonValue examCodeValue = root.value(QStringLiteral("examCode"));
    if (!examCodeValue.isString()) {
        return fail(error, "examCode must be a string");
    }
    const QString examCode = examCodeValue.toString();
    const std::string examCodeStd = examCode.toStdString();

    int optionCount = 0;
    if (!readInteger(root.value(QStringLiteral("optionCount")), optionCount)) {
        return fail(error, "optionCount must be an integer");
    }

    double pageAspectRatio = 0.0;
    if (!readNumber(root.value(QStringLiteral("pageAspectRatio")), pageAspectRatio)) {
        return fail(error, "pageAspectRatio must be a number");
    }

    const QJsonValue answersValue = root.value(QStringLiteral("answers"));
    if (!answersValue.isObject()) {
        return fail(error, "answers must be a JSON object");
    }
    const QJsonObject answersObject = answersValue.toObject();

    struct RawAnswer {
        int number = 0;
        std::vector<std::string> correctAnswers;
    };
    std::vector<RawAnswer> rawAnswers;
    rawAnswers.reserve(static_cast<std::size_t>(answersObject.size()));
    for (auto it = answersObject.constBegin(); it != answersObject.constEnd(); ++it) {
        bool numberOk = false;
        const int number = it.key().toInt(&numberOk);
        if (!numberOk) {
            return fail(error, "answers key \"" + it.key().toStdString()
                                   + "\" is not a question number");
        }
        if (!it.value().isString()) {
            return fail(error, "answer for question " + std::to_string(number)
                                   + " must be a string");
        }
        RawAnswer raw;
        raw.number = number;
        const QString letters = it.value().toString();
        for (const QChar character : letters) {
            if (character.isSpace() || character == QLatin1Char(',')) {
                continue;
            }
            // Stored normalized to uppercase, matching core's own
            // normalization of answer letters ("a" and "A" are the same
            // option).
            raw.correctAnswers.push_back(QString(character.toUpper()).toStdString());
        }
        rawAnswers.push_back(std::move(raw));
    }
    std::sort(rawAnswers.begin(), rawAnswers.end(),
              [](const RawAnswer& left, const RawAnswer& right) {
                  return left.number < right.number;
              });

    ExamConfig config;
    config.key.examCode = examCodeStd;
    config.key.optionCount = optionCount;
    config.key.entries.reserve(rawAnswers.size());
    for (RawAnswer& raw : rawAnswers) {
        core::AnswerKeyEntry entry;
        entry.number = raw.number;
        entry.correctAnswers = std::move(raw.correctAnswers);
        config.key.entries.push_back(std::move(entry));
    }

    const QJsonValue layoutValue = root.value(QStringLiteral("layout"));
    if (!layoutValue.isObject()) {
        return fail(error, "layout must be a JSON object");
    }
    const QJsonObject layoutObject = layoutValue.toObject();

    config.layout.examCode = examCodeStd;
    config.layout.pageAspectRatio = pageAspectRatio;

    const QJsonValue boxesValue = layoutObject.value(QStringLiteral("studentInfoBoxes"));
    if (!boxesValue.isUndefined()) {
        if (!boxesValue.isArray()) {
            return fail(error, "layout.studentInfoBoxes must be an array");
        }
        const QJsonArray boxes = boxesValue.toArray();
        for (qsizetype i = 0; i < boxes.size(); ++i) {
            const QJsonValue item = boxes.at(i);
            if (!item.isObject()) {
                return fail(error, withIndex("layout.studentInfoBoxes[", i) + "] must be an object");
            }
            const QJsonObject object = item.toObject();
            const QJsonValue idValue = object.value(QStringLiteral("id"));
            if (!idValue.isString()) {
                return fail(error, withIndex("layout.studentInfoBoxes[", i) + "].id must be a string");
            }
            imaging::StudentInfoBox box;
            box.id = idValue.toString().toStdString();
            if (!readRect(object.value(QStringLiteral("bounds")), box.bounds)) {
                return fail(error, withIndex("layout.studentInfoBoxes[", i)
                                       + "].bounds must be [x, y, width, height]");
            }
            config.layout.studentInfoBoxes.push_back(std::move(box));
        }
    }

    const QJsonValue marksValue = layoutObject.value(QStringLiteral("calibrationMarks"));
    if (!marksValue.isArray()) {
        return fail(error, "layout.calibrationMarks must be an array of exactly 4 marks");
    }
    const QJsonArray marks = marksValue.toArray();
    if (marks.size() != 4) {
        return fail(error, "layout.calibrationMarks must contain exactly 4 marks");
    }
    for (qsizetype i = 0; i < marks.size(); ++i) {
        imaging::CalibrationMark mark;
        if (!readBubble(marks.at(i), pageAspectRatio, mark.center, mark.radiusX, mark.radiusY)) {
            return fail(error, withIndex("layout.calibrationMarks[", i)
                                   + "] must be { center: [x, y], radius: r }");
        }
        config.layout.calibrationMarks[static_cast<std::size_t>(i)] = mark;
    }

    const QJsonValue questionsValue = layoutObject.value(QStringLiteral("questions"));
    if (!questionsValue.isArray()) {
        return fail(error, "layout.questions must be an array");
    }
    const QJsonArray questions = questionsValue.toArray();
    config.layout.questions.reserve(static_cast<std::size_t>(questions.size()));
    for (qsizetype i = 0; i < questions.size(); ++i) {
        const QJsonValue item = questions.at(i);
        if (!item.isObject()) {
            return fail(error, withIndex("layout.questions[", i) + "] must be an object");
        }
        const QJsonObject object = item.toObject();
        imaging::QuestionRegion question;
        if (!readInteger(object.value(QStringLiteral("number")), question.questionNumber)) {
            return fail(error, withIndex("layout.questions[", i) + "].number must be an integer");
        }
        const QJsonValue optionsValue = object.value(QStringLiteral("options"));
        if (!optionsValue.isArray()) {
            return fail(error, withIndex("layout.questions[", i) + "].options must be an array");
        }
        const QJsonArray options = optionsValue.toArray();
        question.options.reserve(static_cast<std::size_t>(options.size()));
        for (qsizetype j = 0; j < options.size(); ++j) {
            imaging::BubbleRegion bubble;
            if (!readBubble(options.at(j), pageAspectRatio, bubble.center,
                            bubble.radiusX, bubble.radiusY)) {
                return fail(error, withIndex("layout.questions[", i) + "].options["
                                       + std::to_string(static_cast<long long>(j))
                                       + "] must be { center: [x, y], radius: r }");
            }
            question.options.push_back(std::move(bubble));
        }
        config.layout.questions.push_back(std::move(question));
    }

    const core::AnswerKeyError keyError = core::validateAnswerKey(config.key);
    if (!keyError.ok()) {
        return fail(error, keyError.message.empty() ? "answer key fails validation"
                                                    : keyError.message);
    }
    const imaging::SheetLayoutError layoutError = imaging::validateSheetLayout(config.layout);
    if (!layoutError.ok()) {
        return fail(error, layoutError.message.empty() ? "sheet layout fails validation"
                                                       : layoutError.message);
    }

    // The key must grade exactly the sheet the layout describes - the
    // same contract ScanSession enforces at construction. Rejecting an
    // incompatible pair here keeps it from reaching the pipeline, where
    // a rejected rebuild would otherwise leave the operator looking at
    // the new exam while the old session keeps grading.
    if (config.key.examCode != config.layout.examCode) {
        return fail(error, "answer key exam code does not match the sheet layout");
    }
    if (config.key.entries.size() != config.layout.questions.size()) {
        return fail(error, "answer key question count ("
                                + std::to_string(config.key.entries.size())
                                + ") does not match the sheet layout ("
                                + std::to_string(config.layout.questions.size()) + ")");
    }
    for (std::size_t i = 0; i < config.key.entries.size(); ++i) {
        const int options = static_cast<int>(config.layout.questions[i].options.size());
        const int number = config.key.entries[i].number;
        if (options < 1) {
            return fail(error, "layout question " + std::to_string(number)
                                   + " has no options");
        }
        if (config.key.optionCount > 0 && config.key.optionCount != options) {
            return fail(error,
                        std::string("answer key optionCount does not match the options of "
                                    "question ")
                            + std::to_string(number));
        }
        for (const std::string& answer : config.key.entries[i].correctAnswers) {
            // Case-insensitive, like core::validateAnswerKey: a lowercase
            // letter is a valid option letter and must not fail here.
            const int letter = answer.empty()
                ? -1
                : std::toupper(static_cast<unsigned char>(answer[0])) - 'A';
            if (letter < 0 || letter >= options) {
                return fail(error, "correct answer of question "
                                       + std::to_string(number)
                                       + " is outside the question's options");
            }
        }
    }

    return config;
}

} // namespace exam_scanner::app
