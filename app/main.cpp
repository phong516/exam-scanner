// Exam Scanner - application entry point (composition root).
//
// Creates the Qt application object and shows the main window. Future
// milestones wire the service modules into the UI here; see
// docs/ARCHITECTURE.md.

#include <exam_scanner/core/version.hpp>
#include <exam_scanner/ui/MainWindow.hpp>

#include <QApplication>
#include <QString>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    QApplication::setOrganizationName(QStringLiteral("ExamScanner"));
    QApplication::setApplicationName(QStringLiteral("ExamScanner"));
    QApplication::setApplicationVersion(
        QString::fromStdString(exam_scanner::core::versionString()));

    exam_scanner::ui::MainWindow window;
    window.resize(1200, 800);
    window.show();

    return app.exec();
}
