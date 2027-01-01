// Exam Scanner - application entry point (composition root).
//
// Creates the Qt application object, resolves the exam configuration,
// wires the scanning pipeline into the main window through ScanController
// and shows the window (docs/ARCHITECTURE.md §4.2).

#include "app_settings.hpp"
#include "exam_config.hpp"
#include "metatypes.hpp"
#include "scan_controller.hpp"

#include <exam_scanner/core/result.hpp>
#include <exam_scanner/core/version.hpp>
#include <exam_scanner/ui/MainWindow.hpp>

#include <QApplication>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QMetaType>
#include <QStatusBar>
#include <QString>
#include <QStringList>

#include <optional>
#include <string>

namespace {

/// Returns the path passed after `--config` on the command line, or an
/// empty string when the option is absent or has no value.
QString configFromArguments(const QStringList& arguments)
{
    for (int i = 1; i < arguments.size(); ++i) {
        if (arguments.at(i) == QStringLiteral("--config")) {
            if (i + 1 < arguments.size()) {
                return arguments.at(i + 1);
            }
            return QString();
        }
    }
    return QString();
}

/// Returns the directory passed after `--models` on the command line, or
/// an empty string when the option is absent or has no value.
QString modelsFromArguments(const QStringList& arguments)
{
    for (int i = 1; i < arguments.size(); ++i) {
        if (arguments.at(i) == QStringLiteral("--models")) {
            if (i + 1 < arguments.size()) {
                return arguments.at(i + 1);
            }
            return QString();
        }
    }
    return QString();
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    QApplication::setOrganizationName(QStringLiteral("ExamScanner"));
    QApplication::setApplicationName(QStringLiteral("ExamScanner"));
    QApplication::setApplicationVersion(
        QString::fromStdString(exam_scanner::core::versionString()));

    // Must be registered before any queued StudentResult delivery.
    qRegisterMetaType<exam_scanner::core::StudentResult>();

    // Application preferences (M7b, ARCHITECTURE 4.7): INI file next to
    // the executable so a portable install carries its own settings.
    // Declared before the window and the controller: main owns it and it
    // outlives both.
    const QString settingsPath = QDir(QCoreApplication::applicationDirPath())
                                     .filePath(QStringLiteral("settings.ini"));
    exam_scanner::app::AppSettings settings(settingsPath);

    const QStringList arguments = QCoreApplication::arguments();

    // VietOCR model directory: the `--models` option (remembered so later
    // launches work without it), else the remembered directory, else a
    // `models` directory deployed next to the executable. Empty keeps
    // manual identity entry (spec 4.2 without OCR).
    QString ocrModelsDirectory = modelsFromArguments(arguments);
    if (!ocrModelsDirectory.isEmpty()) {
        settings.setOcrModelsDirectory(ocrModelsDirectory);
    } else {
        ocrModelsDirectory = settings.ocrModelsDirectory();
        if (ocrModelsDirectory.isEmpty()) {
            const QString candidate = QDir(QCoreApplication::applicationDirPath())
                                          .filePath(QStringLiteral("models"));
            if (QFileInfo::exists(candidate)) {
                ocrModelsDirectory = candidate;
            }
        }
    }

    // Exam configuration: `--config`, else the last successfully loaded
    // path while that file still exists, else `exam-config.json` next to
    // the executable, else none.
    QString configPath = configFromArguments(arguments);
    if (configPath.isEmpty()) {
        const QString remembered = settings.lastExamConfigPath();
        if (!remembered.isEmpty() && QFileInfo::exists(remembered)) {
            configPath = remembered;
        } else {
            const QString candidate = QDir(QCoreApplication::applicationDirPath())
                                          .filePath(QStringLiteral("exam-config.json"));
            if (QFileInfo::exists(candidate)) {
                configPath = candidate;
            }
        }
    }

    std::optional<exam_scanner::app::ExamConfig> config;
    std::string configError;
    if (!configPath.isEmpty()) {
        exam_scanner::app::ExamConfigError error;
        config = exam_scanner::app::loadExamConfig(configPath, error);
        if (config) {
            // Remember only a successfully loaded config; absolute so the
            // next launch works from any working directory.
            settings.setLastExamConfigPath(QFileInfo(configPath).absoluteFilePath());
        } else {
            configError = error.message;
        }
    }

    exam_scanner::ui::MainWindow window;
    exam_scanner::app::ScanController controller(window, settings);
    controller.start(config, ocrModelsDirectory);

    window.resize(1200, 800);
    window.show();

    if (!configError.empty()) {
        // The loader's English diagnostic goes to the log only; the
        // dialog stays Vietnamese (spec 1: every user-facing message is
        // Vietnamese). main() has no QObject context, so the user-facing
        // literals go through QCoreApplication::translate().
        qWarning().noquote() << "ExamScanner: exam config load failed:"
                             << QString::fromStdString(configError);
        QMessageBox::critical(
            &window,
            QCoreApplication::translate("MainWindow", "Lỗi cấu hình đề thi"),
            QCoreApplication::translate("MainWindow",
                                        "Không nạp được cấu hình đề thi."));
    } else if (!config) {
        // No exam loaded: the operator can watch the preview but no
        // grading can happen; make that state visible (spec 1: every
        // user-facing message is Vietnamese).
        window.statusBar()->showMessage(QCoreApplication::translate(
            "MainWindow",
            "Chưa nạp cấu hình đề thi — dùng Tệp → Mở cấu hình đề thi…"));
    }

    const int exitCode = app.exec();

    // Join the pipeline thread and release the worker before the window
    // and the application object are destroyed.
    controller.shutdown();

    return exitCode;
}
