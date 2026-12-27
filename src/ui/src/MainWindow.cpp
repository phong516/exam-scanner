#include <exam_scanner/ui/MainWindow.hpp>

#include <exam_scanner/core/version.hpp>

#include <QAction>
#include <QFrame>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSplitter>
#include <QStatusBar>
#include <QString>

namespace exam_scanner::ui {
namespace {

QLabel* makePlaceholderLabel(const QString& text)
{
    auto* label = new QLabel(text);
    label->setAlignment(Qt::AlignCenter);
    label->setWordWrap(true);
    label->setFrameShape(QFrame::StyledPanel);
    label->setMinimumHeight(160);
    return label;
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("Phần mềm quét bài thi"));

    createMenus();

    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(createCameraArea());
    splitter->addWidget(createResultsArea());
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    setCentralWidget(splitter);

    statusBar()->showMessage(tr("Sẵn sàng"));
}

void MainWindow::createMenus()
{
    // Only "Thoát" and "Giới thiệu" are wired up in this milestone; the
    // remaining actions are placeholders until their features land.
    QMenu* fileMenu = menuBar()->addMenu(tr("Tệp"));
    fileMenu->addAction(tr("Phiên làm việc mới"));
    fileMenu->addAction(tr("Xuất kết quả"));
    QAction* exitAction = fileMenu->addAction(tr("Thoát"));
    connect(exitAction, &QAction::triggered, this, &QWidget::close);

    QMenu* cameraMenu = menuBar()->addMenu(tr("Camera"));
    cameraMenu->addAction(tr("Chọn camera"));
    cameraMenu->addAction(tr("Tạm dừng"));
    cameraMenu->addAction(tr("Tiếp tục"));
    cameraMenu->addAction(tr("Kết nối lại camera"));

    QMenu* helpMenu = menuBar()->addMenu(tr("Trợ giúp"));
    QAction* aboutAction = helpMenu->addAction(tr("Giới thiệu"));
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAboutDialog);
}

QWidget* MainWindow::createCameraArea()
{
    return makePlaceholderLabel(tr("Chưa kết nối camera"));
}

QWidget* MainWindow::createResultsArea()
{
    return makePlaceholderLabel(
        tr("Chưa có học sinh nào hoàn thành.\n"
           "Danh sách học sinh đã hoàn thành sẽ hiển thị tại đây."));
}

void MainWindow::showAboutDialog()
{
    const QString version = QString::fromStdString(core::versionString());
    QMessageBox::about(
        this,
        tr("Giới thiệu"),
        tr("<b>Phần mềm quét bài thi</b><br>"
           "Phiên bản %1<br><br>"
           "Ứng dụng quét và chấm điểm bài thi trắc nghiệm, hoạt động hoàn toàn ngoại tuyến.")
            .arg(version));
}

} // namespace exam_scanner::ui
