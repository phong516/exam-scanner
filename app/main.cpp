// Exam Scanner - application entry point (composition root).
//
// Creates the Qt application object, resolves the exam configuration,
// wires the scanning pipeline into the main window through ScanController
// and shows the window (docs/ARCHITECTURE.md §4.2).

#include "exam_config.hpp"
#include "metatypes.hpp"
#include "scan_controller.hpp"

#include <exam_scanner/core/result.hpp>
#include <exam_scanner/core/version.hpp>
#include <exam_scanner/ui/MainWindow.hpp>

#include <QApplication>
#include <QCoreApplication>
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

/// Returns the VietOCR model directory: the `--models <dir>` option, or
/// a `models` directory deployed next to the executable. Empty keeps
/// manual identity entry (spec 4.2 without OCR).
QString ocrModelsFromArguments(const QStringList& arguments)
{
    for (int i = 1; i < arguments.size(); ++i) {
        if (arguments.at(i) == QStringLiteral("--models")) {
            if (i + 1 < arguments.size()) {
                return arguments.at(i + 1);
            }
            return QString();
        }
    }
    const QString candidate =
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("models"));
    return QFileInfo::exists(candidate) ? candidate : QString();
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

    QString configPath = configFromArguments(QCoreApplication::arguments());
    if (configPath.isEmpty()) {
        const QString candidate =
            QDir(QCoreApplication::applicationDirPath())
                .filePath(QStringLiteral("exam-config.json"));
        if (QFileInfo::exists(candidate)) {
            configPath = candidate;
        }
    }

    std::optional<exam_scanner::app::ExamConfig> config;
    std::string configError;
    if (!configPath.isEmpty()) {
        exam_scanner::app::ExamConfigError error;
        config = exam_scanner::app::loadExamConfig(configPath, error);
        if (!config) {
            configError = error.message;
        }
    }

    exam_scanner::ui::MainWindow window;
    exam_scanner::app::ScanController controller(window);
    controller.start(config, ocrModelsFromArguments(QCoreApplication::arguments()));

    window.resize(1200, 800);
    window.show();

    if (!configError.empty()) {
        QMessageBox::critical(&window, QStringLiteral("Lỗi cấu hình đề thi"),
                              QStringLiteral("Không nạp được cấu hình đề thi.")
                                  + QStringLiteral("\n\n")
                                  + QString::fromStdString(configError));
    } else if (!config) {
        // No exam loaded: the operator can watch the preview but no
        // grading can happen; make that state visible (spec 1: every
        // user-facing message is Vietnamese).
        window.statusBar()->showMessage(
            QStringLiteral("Chưa nạp cấu hình đề thi — dùng Tệp → Mở cấu hình đề thi…"));
    }

    const int exitCode = app.exec();

    // Join the pipeline thread and release the worker before the window
    // and the application object are destroyed.
    controller.shutdown();

    return exitCode;
}
