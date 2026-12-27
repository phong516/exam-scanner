#pragma once

#include <QMainWindow>

namespace exam_scanner::ui {

/// Main application window.
///
/// Milestone M2 shell: menu bar, camera-preview placeholder, completed-
/// students placeholder, and status bar. All user-facing text is in
/// Vietnamese; this class contains no business logic.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    void createMenus();
    QWidget* createCameraArea();
    QWidget* createResultsArea();
    void showAboutDialog();
};

} // namespace exam_scanner::ui
