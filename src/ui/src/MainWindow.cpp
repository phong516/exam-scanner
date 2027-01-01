#include <exam_scanner/ui/MainWindow.hpp>

#include <exam_scanner/core/version.hpp>

#include <QAction>
#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QString>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include <cmath>
#include <vector>

namespace exam_scanner::ui {

/// Camera preview widget: paints the latest frame scaled to fit with
/// Qt::KeepAspectRatio and overlays the detected paper quad. Private to
/// the UI implementation (no Q_OBJECT needed: no signals or slots).
class PreviewWidget final : public QWidget {
public:
    explicit PreviewWidget(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setMinimumHeight(200);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setFrame(const QImage& frame, const QVector<QPointF>& paperCorners,
                  bool paperDetected, bool pageAccepted)
    {
        frame_ = frame;
        corners_ = paperCorners;
        paperDetected_ = paperDetected;
        pageAccepted_ = pageAccepted;
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);

        if (frame_.isNull()) {
            painter.setPen(QColor(0x80, 0x80, 0x80));
            painter.drawText(rect(), Qt::AlignCenter,
                             QStringLiteral("Chưa kết nối camera"));
            return;
        }

        const QSize scaled = frame_.size().scaled(size(), Qt::KeepAspectRatio);
        if (scaled.isEmpty()) {
            return;
        }

        const QRect target((width() - scaled.width()) / 2,
                           (height() - scaled.height()) / 2,
                           scaled.width(), scaled.height());
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(target, frame_);

        if (paperDetected_ && corners_.size() == 4) {
            QPolygonF polygon;
            for (const QPointF& corner : corners_) {
                polygon.append(QPointF(
                    static_cast<double>(target.x())
                        + corner.x() * static_cast<double>(target.width()),
                    static_cast<double>(target.y())
                        + corner.y() * static_cast<double>(target.height())));
            }
            const QColor color = pageAccepted_ ? QColor(0x2E, 0x7D, 0x32)
                                               : QColor(0xC6, 0x28, 0x28);
            QPen pen(color);
            pen.setWidth(3);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawPolygon(polygon);
        }
    }

private:
    QImage frame_;
    QVector<QPointF> corners_;
    bool paperDetected_ = false;
    bool pageAccepted_ = false;
};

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

    showStatus(static_cast<int>(ScanStatus::Idle));
    setExamInfo(QString(), 0);
    updateScanCounter();
}

void MainWindow::createMenus()
{
    QMenu* fileMenu = menuBar()->addMenu(tr("Tệp"));

    QAction* newSessionAction = fileMenu->addAction(tr("Phiên làm việc mới"));
    connect(newSessionAction, &QAction::triggered, this, [this] { startNewSession(); });

    QAction* openConfigAction = fileMenu->addAction(tr("Mở cấu hình đề thi…"));
    connect(openConfigAction, &QAction::triggered, this, [this] { openExamConfig(); });

    QAction* exportAction = fileMenu->addAction(tr("Xuất kết quả"));
    connect(exportAction, &QAction::triggered, this, [this] { exportResults(); });

    QAction* exitAction = fileMenu->addAction(tr("Thoát"));
    connect(exitAction, &QAction::triggered, this, &QWidget::close);

    QMenu* cameraMenu = menuBar()->addMenu(tr("Camera"));

    QAction* chooseAction = cameraMenu->addAction(tr("Chọn camera"));
    connect(chooseAction, &QAction::triggered, this, [this] { chooseCamera(); });

    pauseAction_ = cameraMenu->addAction(tr("Tạm dừng"));
    connect(pauseAction_, &QAction::triggered, this,
            [this] { emit cameraPauseRequested(); });
    pauseAction_->setEnabled(false);

    resumeAction_ = cameraMenu->addAction(tr("Tiếp tục"));
    connect(resumeAction_, &QAction::triggered, this,
            [this] { emit cameraResumeRequested(); });
    resumeAction_->setEnabled(false);

    stopAction_ = cameraMenu->addAction(tr("Dừng camera"));
    connect(stopAction_, &QAction::triggered, this,
            [this] { emit cameraStopRequested(); });
    stopAction_->setEnabled(false);

    reconnectAction_ = cameraMenu->addAction(tr("Kết nối lại camera"));
    connect(reconnectAction_, &QAction::triggered, this,
            [this] { emit cameraReconnectRequested(); });
    reconnectAction_->setEnabled(false);

    QMenu* helpMenu = menuBar()->addMenu(tr("Trợ giúp"));
    QAction* aboutAction = helpMenu->addAction(tr("Giới thiệu"));
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAboutDialog);
}

QWidget* MainWindow::createCameraArea()
{
    auto* container = new QWidget(this);
    auto* layout = new QVBoxLayout(container);
    layout->setContentsMargins(6, 6, 6, 6);

    preview_ = new PreviewWidget(container);
    layout->addWidget(preview_, 1);

    statusLabel_ = new QLabel(container);
    layout->addWidget(statusLabel_);

    auto* studentRow = new QHBoxLayout();

    studentNameEdit_ = new QLineEdit(container);
    studentNameEdit_->setPlaceholderText(tr("Tên học sinh"));
    studentNameEdit_->setAccessibleName(tr("Tên học sinh"));
    studentNameEdit_->setClearButtonEnabled(true);
    studentRow->addWidget(studentNameEdit_, 1);

    classNameEdit_ = new QLineEdit(container);
    classNameEdit_->setPlaceholderText(tr("Lớp"));
    classNameEdit_->setAccessibleName(tr("Lớp"));
    classNameEdit_->setClearButtonEnabled(true);
    studentRow->addWidget(classNameEdit_, 1);

    examCodeLabel_ = new QLabel(container);
    studentRow->addWidget(examCodeLabel_);

    scanCountLabel_ = new QLabel(container);
    studentRow->addWidget(scanCountLabel_);

    layout->addLayout(studentRow);

    connect(studentNameEdit_, &QLineEdit::textChanged, this,
            [this] { emitStudentIdentity(); });
    connect(classNameEdit_, &QLineEdit::textChanged, this,
            [this] { emitStudentIdentity(); });

    return container;
}

QWidget* MainWindow::createResultsArea()
{
    resultsTree_ = new QTreeWidget(this);
    resultsTree_->setColumnCount(5);
    resultsTree_->setHeaderLabels({tr("Học sinh"), tr("Lớp"), tr("Mã đề"),
                                   tr("Kết quả"), tr("Không xác định")});
    resultsTree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    resultsTree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    resultsTree_->setSelectionMode(QAbstractItemView::SingleSelection);
    resultsTree_->header()->setSectionResizeMode(QHeaderView::Stretch);
    resultsTree_->setAlternatingRowColors(true);
    resultsTree_->setIndentation(16);
    resultsTree_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(resultsTree_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) { showResultsContextMenu(pos); });
    return resultsTree_;
}

void MainWindow::showFrame(const QImage& frame, const QVector<QPointF>& paperCorners,
                           bool paperDetected, bool pageAccepted)
{
    preview_->setFrame(frame, paperCorners, paperDetected, pageAccepted);
}

void MainWindow::showStatus(int status)
{
    QString text;
    ScanStatus parsed = ScanStatus::Idle;

    switch (static_cast<ScanStatus>(status)) {
    case ScanStatus::Idle:
        parsed = ScanStatus::Idle;
        cameraState_ = ScanStatus::Idle;
        text = tr("Chưa kết nối camera");
        break;
    case ScanStatus::OpeningCamera:
        parsed = ScanStatus::OpeningCamera;
        cameraState_ = ScanStatus::OpeningCamera;
        text = tr("Đang mở camera…");
        break;
    case ScanStatus::Running:
        parsed = ScanStatus::Running;
        cameraState_ = ScanStatus::Running;
        text = tr("Đang quét");
        break;
    case ScanStatus::Paused:
        parsed = ScanStatus::Paused;
        cameraState_ = ScanStatus::Paused;
        text = tr("Đã tạm dừng");
        break;
    case ScanStatus::CameraError:
        parsed = ScanStatus::CameraError;
        cameraState_ = ScanStatus::CameraError;
        text = tr("Lỗi camera — hãy kết nối lại");
        break;
    case ScanStatus::Reconnecting:
        parsed = ScanStatus::Reconnecting;
        cameraState_ = ScanStatus::Reconnecting;
        text = tr("Đang kết nối lại camera…");
        break;
    case ScanStatus::PaperInProgress:
        // Per-frame recognition outcomes inform the operator but never
        // change the camera's control state (the camera keeps running).
        parsed = ScanStatus::PaperInProgress;
        text = tr("Trang hiện tại đã được xử lý");
        break;
    case ScanStatus::DuplicatePage:
        parsed = ScanStatus::DuplicatePage;
        text = tr("Trang đã được quét trước đó");
        break;
    case ScanStatus::PageUncertain:
        parsed = ScanStatus::PageUncertain;
        text = tr("Trang chưa rõ — hãy đặt lại trang");
        break;
    case ScanStatus::PreprocessFailed:
        parsed = ScanStatus::PreprocessFailed;
        text = tr("Không nhận thấy giấy trong khung hình");
        break;
    case ScanStatus::RecognitionFailed:
        parsed = ScanStatus::RecognitionFailed;
        text = tr("Không nhận dạng được vết viết trên trang");
        break;
    case ScanStatus::StudentCompleted:
        parsed = ScanStatus::StudentCompleted;
        text = tr("Đã hoàn thành học sinh: %1")
                   .arg(lastCompletedName_.isEmpty() ? QStringLiteral("—")
                                                     : lastCompletedName_);
        break;
    case ScanStatus::IdentityNeeded:
        // Pipeline state, not a camera state: the camera keeps running.
        parsed = ScanStatus::IdentityNeeded;
        text = tr("Cần xác nhận thông tin học sinh");
        break;
    default:
        return;
    }

    currentStatus_ = parsed;
    statusLabel_->setText(text);
    updateCameraActions();
}

void MainWindow::updateCameraActions()
{
    pauseAction_->setEnabled(cameraState_ == ScanStatus::Running);
    resumeAction_->setEnabled(cameraState_ == ScanStatus::Paused);
    // A paused camera still holds the device, so stopping it must work too.
    stopAction_->setEnabled(cameraState_ == ScanStatus::Running
                            || cameraState_ == ScanStatus::Paused);
    reconnectAction_->setEnabled(cameraState_ == ScanStatus::CameraError);
}

void MainWindow::studentCompleted(const exam_scanner::core::StudentResult& student)
{
    // Keep the full result alongside the tree row (same index and lifetime).
    completedStudents_.push_back(student);

    auto* studentItem = new QTreeWidgetItem(resultsTree_);
    studentItem->setText(0, QString::fromStdString(student.name));
    studentItem->setText(1, QString::fromStdString(student.className));
    studentItem->setText(2, QString::fromStdString(student.examCode));
    studentItem->setText(3, QStringLiteral("%1/%2")
                                  .arg(student.correctCount())
                                  .arg(student.totalQuestions()));
    studentItem->setTextAlignment(3, Qt::AlignCenter);

    const int uncertain = student.uncertainCount();
    studentItem->setText(4, QString::number(uncertain));
    studentItem->setTextAlignment(4, Qt::AlignCenter);
    if (uncertain > 0) {
        studentItem->setForeground(4, QBrush(QColor(0xC6, 0x28, 0x28)));
    }

    // Per-question answer rows (spec 7.2): Câu / Bài làm / Đáp án /
    // Kết quả. The tree's columns belong to the student summary above
    // ("Học sinh / Lớp / Mã đề / Kết quả / Không xác định") and a
    // QTreeWidget cannot carry a second header row, so each child row
    // states its own labels in column 0 and is spanned across all
    // columns; otherwise the labels would sit under the wrong headers.
    for (const exam_scanner::core::QuestionResult& answer : student.answers) {
        auto* questionItem = new QTreeWidgetItem(studentItem);

        QString selected;
        for (std::size_t i = 0; i < answer.selectedAnswers.size(); ++i) {
            if (i > 0) {
                selected += QStringLiteral(", ");
            }
            selected += QString::fromStdString(answer.selectedAnswers[i]);
        }

        QString correct;
        for (std::size_t i = 0; i < answer.correctAnswers.size(); ++i) {
            if (i > 0) {
                correct += QStringLiteral(", ");
            }
            correct += QString::fromStdString(answer.correctAnswers[i]);
        }

        // Status wins over isCorrect (same rule as correctCount()):
        // Đúng/Sai only for Answered questions.
        QString statusText;
        switch (answer.status) {
        case exam_scanner::core::QuestionStatus::Answered:
            statusText = answer.isCorrect ? tr("Đúng") : tr("Sai");
            break;
        case exam_scanner::core::QuestionStatus::Unanswered:
            statusText = tr("Bỏ trống");
            break;
        case exam_scanner::core::QuestionStatus::Uncertain:
            statusText = tr("Không xác định");
            questionItem->setForeground(0, QBrush(QColor(0xC6, 0x28, 0x28)));
            break;
        case exam_scanner::core::QuestionStatus::Invalid:
            statusText = tr("Không hợp lệ");
            questionItem->setForeground(0, QBrush(QColor(0xC6, 0x28, 0x28)));
            break;
        }
        // An unanswered question has no selected letters; "—" keeps the
        // "Bài làm" field readable instead of leaving it blank.
        questionItem->setText(
            0, tr("Câu %1 — Bài làm: %2 — Đáp án: %3 — Kết quả: %4")
                   .arg(QString::number(answer.questionNumber),
                        selected.isEmpty() ? QStringLiteral("—") : selected,
                        correct.isEmpty() ? QStringLiteral("—") : correct,
                        statusText));
        questionItem->setFirstColumnSpanned(true);
    }

    lastCompletedName_ = QString::fromStdString(student.name);
    updateScanCounter();

    // Only the newly completed student is expanded (spec 7.2).
    const int row = resultsTree_->indexOfTopLevelItem(studentItem);
    for (int i = 0; i < resultsTree_->topLevelItemCount(); ++i) {
        resultsTree_->topLevelItem(i)->setExpanded(i == row);
    }
    resultsTree_->scrollToItem(studentItem);
    resultsTree_->setCurrentItem(studentItem);

    if (currentStatus_ == ScanStatus::StudentCompleted) {
        statusLabel_->setText(tr("Đã hoàn thành học sinh: %1").arg(lastCompletedName_));
    }
}

void MainWindow::clearCompletedStudents()
{
    resultsTree_->clear();
    completedStudents_.clear();
    lastCompletedName_.clear();
    updateScanCounter();
}

void MainWindow::sessionReset()
{
    // Acknowledged reset (spec 10): results, counter and the current
    // student identity all belong to the old session.
    clearCompletedStudents();
    studentNameEdit_->clear();
    classNameEdit_->clear();
}

void MainWindow::setExamInfo(const QString& examCode, int questionCount)
{
    questionCount_ = questionCount;
    examCodeLabel_->setText(examCode.isEmpty() ? tr("Mã đề: —")
                                                : tr("Mã đề: %1").arg(examCode));
    examCodeLabel_->setToolTip(questionCount > 0
                                   ? tr("Tổng số câu hỏi: %1").arg(questionCount)
                                   : QString());
}

void MainWindow::setCameraDevices(const QStringList& descriptions, const QStringList& ids,
                                  const QString& currentDeviceId)
{
    cameraDescriptions_ = descriptions;
    cameraIds_ = ids;
    currentCameraId_ = currentDeviceId;
}

void MainWindow::identityNeeded(int pageId, const QString& nameGuess,
                                const QString& classGuess, double confidence)
{
    if (identityDialogActive_) {
        // A dialog is already open: the newest page wins (the older
        // pending page has been replaced anyway); it is shown once the
        // operator finishes with the current dialog.
        queuedIdentityRequest_ = IdentityRequest{pageId, nameGuess, classGuess,
                                                 confidence};
        return;
    }
    activeIdentityRequest_ = IdentityRequest{pageId, nameGuess, classGuess, confidence};
    showIdentityDialog();
}

void MainWindow::showIdentityDialog()
{
    const IdentityRequest request = activeIdentityRequest_;
    identityDialogActive_ = true;

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Xác nhận thông tin học sinh"));
    auto* layout = new QVBoxLayout(&dialog);

    auto* hint = new QLabel(
        tr("Không đọc được thông tin học sinh đủ tin cậy (độ tin cậy: %1%).\n"
           "Vui lòng kiểm tra và sửa thông tin trên tờ bài.")
            .arg(std::lround(request.confidence * 100.0)),
        &dialog);
    layout->addWidget(hint);

    auto* nameEdit = new QLineEdit(request.name, &dialog);
    nameEdit->setPlaceholderText(tr("Tên học sinh"));
    layout->addWidget(nameEdit);

    auto* classEdit = new QLineEdit(request.className, &dialog);
    classEdit->setPlaceholderText(tr("Lớp"));
    layout->addWidget(classEdit);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         &dialog);
    auto* confirmButton = buttons->button(QDialogButtonBox::Ok);
    confirmButton->setText(tr("Xác nhận"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Hủy"));
    layout->addWidget(buttons);

    // An empty identity would archive an unidentified student; the
    // session rejects it too, but the dialog prevents it up front.
    auto validate = [nameEdit, classEdit, confirmButton](const QString&) {
        confirmButton->setEnabled(!nameEdit->text().trimmed().isEmpty()
                                  && !classEdit->text().trimmed().isEmpty());
    };
    validate(QString());
    connect(nameEdit, &QLineEdit::textChanged, &dialog, validate);
    connect(classEdit, &QLineEdit::textChanged, &dialog, validate);

    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    const int pageId = request.pageId;
    if (dialog.exec() == QDialog::Accepted) {
        emit identityConfirmed(pageId, nameEdit->text().trimmed(),
                               classEdit->text().trimmed());
    } else {
        // The operator aborts this sheet; it must be removed from view.
        emit identityCancelled(pageId);
    }
    identityDialogActive_ = false;

    if (queuedIdentityRequest_) {
        activeIdentityRequest_ = *queuedIdentityRequest_;
        queuedIdentityRequest_.reset();
        showIdentityDialog();
    }
}

void MainWindow::showAboutDialog()
{
    const QString version = QString::fromStdString(core::versionString());
    QMessageBox::about(
        this,
        tr("Giới thiệu"),
        tr("<b>Phần mềm quét bài thi</b><br>"
           "Phiên bản %1<br><br>"
           "Ứng dụng quét và chấm điểm bài thi trắc nghiệm, hoạt động hoàn toàn ngoại tuyến."
           "<br><br>"
           "Chương trình sử dụng Qt, OpenCV, ONNX Runtime và mô hình VietOCR "
           "(các thư viện mã nguồn mở).")
            .arg(version));
}

void MainWindow::chooseCamera()
{
    if (cameraDescriptions_.isEmpty() || cameraIds_.isEmpty()) {
        // Instance form: the standard buttons would render in English
        // ("OK"), so the only button gets its Vietnamese text.
        QMessageBox warning(this);
        warning.setIcon(QMessageBox::Warning);
        warning.setWindowTitle(tr("Chọn camera"));
        warning.setText(tr("Không tìm thấy camera."));
        warning.setStandardButtons(QMessageBox::Ok);
        warning.button(QMessageBox::Ok)->setText(tr("Đóng"));
        warning.exec();
        return;
    }

    // An index-based dialog: two cameras of the same model can share a
    // description, so the chosen row must not be resolved by text.
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Chọn camera"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* combo = new QComboBox(&dialog);
    combo->addItems(cameraDescriptions_);
    combo->setAccessibleName(tr("Chọn camera"));
    // Preselect the camera in use: accepting the dialog without touching
    // the list must keep that camera, not fall back to the first one.
    if (!currentCameraId_.isEmpty()) {
        const int currentIndex =
            static_cast<int>(cameraIds_.indexOf(currentCameraId_));
        if (currentIndex >= 0 && currentIndex < combo->count()) {
            combo->setCurrentIndex(currentIndex);
        }
    }
    layout->addWidget(combo);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Chọn"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Hủy"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    // Cancel, Esc and the window close button are not a choice: the
    // highlighted row must not reach the pipeline (which would persist
    // it as the selected camera).
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const int index = combo->currentIndex();
    if (index >= 0 && index < cameraIds_.size()) {
        emit cameraSelectRequested(cameraIds_.at(index));
    }
}

void MainWindow::startNewSession()
{
    // Instance form with explicit buttons: the standard Yes/No buttons
    // would render in English. "Hủy" stays the default so Enter/Esc never
    // discards the current results.
    QMessageBox confirm(this);
    confirm.setIcon(QMessageBox::Question);
    confirm.setWindowTitle(tr("Phiên làm việc mới"));
    confirm.setText(tr("Bắt đầu phiên làm việc mới? Kết quả hiện tại chưa xuất sẽ bị mất."));
    QPushButton* startButton = confirm.addButton(tr("Bắt đầu"), QMessageBox::YesRole);
    QPushButton* cancelButton = confirm.addButton(tr("Hủy"), QMessageBox::NoRole);
    confirm.setDefaultButton(cancelButton);
    confirm.setEscapeButton(cancelButton);
    confirm.exec();

    if (confirm.clickedButton() != startButton) {
        return;
    }
    // The pipeline acknowledges with sessionReset(); the results are
    // cleared there, so a completion still in flight cannot land in
    // the "new" session.
    emit newSessionRequested();
}

void MainWindow::exportResults()
{
    if (completedStudents_.empty()) {
        QMessageBox warning(this);
        warning.setIcon(QMessageBox::Warning);
        warning.setWindowTitle(tr("Xuất kết quả"));
        warning.setText(tr("Chưa có học sinh nào hoàn thành."));
        warning.setStandardButtons(QMessageBox::Ok);
        warning.button(QMessageBox::Ok)->setText(tr("Đóng"));
        warning.exec();
        return;
    }

    const QString path = QFileDialog::getSaveFileName(
        this, tr("Xuất kết quả"), QString(), tr("Tệp CSV (*.csv)"));
    if (!path.isEmpty()) {
        emit exportResultsRequested(path);
    }
}

void MainWindow::showResultsContextMenu(const QPoint& pos)
{
    QTreeWidgetItem* item = resultsTree_->itemAt(pos);
    // Only student rows (top-level items) have a detail export; question
    // rows carry their own labels but no action of their own.
    if (item == nullptr || item->parent() != nullptr) {
        return;
    }

    const int studentIndex = resultsTree_->indexOfTopLevelItem(item);
    if (studentIndex < 0
        || static_cast<std::size_t>(studentIndex) >= completedStudents_.size()) {
        return;
    }

    // Snapshot the student by value BEFORE any nested event loop: both
    // the menu and the save dialog process queued events, and a session
    // reset landing in that window can clear-and-refill the row list,
    // making the index point at a different student. The snapshot is
    // always the student the operator actually clicked on.
    const exam_scanner::core::StudentResult student =
        completedStudents_[static_cast<std::size_t>(studentIndex)];

    QMenu menu(this);
    QAction* detailAction = menu.addAction(tr("Xuất chi tiết học sinh"));
    connect(detailAction, &QAction::triggered, this, [this, student] {
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Xuất chi tiết học sinh"), QString(), tr("Tệp CSV (*.csv)"));
        if (!path.isEmpty()) {
            emit exportStudentDetailRequested(path, student);
        }
    });
    menu.exec(resultsTree_->viewport()->mapToGlobal(pos));
}

void MainWindow::openExamConfig()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Mở cấu hình đề thi"), QString(),
        tr("Tệp cấu hình đề thi (*.json)"));
    if (!path.isEmpty()) {
        emit examConfigOpenRequested(path);
    }
}

void MainWindow::emitStudentIdentity()
{
    emit studentIdentityChanged(studentNameEdit_->text(), classNameEdit_->text());
}

void MainWindow::updateScanCounter()
{
    scanCountLabel_->setText(tr("Đã quét: %1").arg(resultsTree_->topLevelItemCount()));
}

} // namespace exam_scanner::ui
