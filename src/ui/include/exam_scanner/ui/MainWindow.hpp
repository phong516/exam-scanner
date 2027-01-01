#pragma once

#include <exam_scanner/core/result.hpp>

#include <QImage>
#include <QMainWindow>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>
#include <vector>

class QAction;
class QLabel;
class QLineEdit;
class QPoint;
class QTreeWidget;

namespace exam_scanner::ui {

/// High-level state of the scanning workflow as shown by the main window.
///
/// The values are stable across queued connections: the composition root
/// pushes status changes to MainWindow::showStatus(int) by casting an
/// enumerator to int. Do not reorder the enumerators; only append.
///
/// Idle/OpeningCamera/Running/Paused/CameraError/Reconnecting describe the
/// CAMERA; the remaining values are per-frame recognition outcomes that
/// inform the operator but do not change the camera's control state.
enum class ScanStatus {
    Idle,
    Running,
    Paused,
    CameraError,
    Reconnecting,
    PaperInProgress,
    DuplicatePage,
    PageUncertain,
    PreprocessFailed,
    RecognitionFailed,
    StudentCompleted,
    OpeningCamera,
    IdentityNeeded,
};

class PreviewWidget;

/// Main application window (PROJECT_SPEC.md §7).
///
/// Presentation only: it knows nothing about cameras, OpenCV or the
/// session pipeline. The composition root (app) pushes frames, status
/// changes and completed students through the public slots and listens
/// to the public signals for user requests. All user-facing text is in
/// Vietnamese; this class contains no business logic.
///
/// Layout: a vertical splitter with the camera area on top (live preview
/// with paper border, status label, current-student row) and the results
/// tree below (one top-level item per completed student, expandable to
/// the per-question answer rows, spec §7.2; each child row states its
/// own Vietnamese labels and spans all columns, since a QTreeWidget
/// cannot have per-level headers). The status bar keeps the initial
/// "Sẵn sàng" message.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

public slots:
    /// Shows the latest preview frame (already converted to RGB by the
    /// composition root). `paperCorners` are four points in normalized
    /// frame coordinates [0,1] ordered TL, TR, BR, BL; they are mapped
    /// through the same fit transform as the frame and drawn as a 3 px
    /// border when `paperDetected` is true: green (#2E7D32) when
    /// `pageAccepted`, red (#C62828) otherwise.
    void showFrame(const QImage& frame, const QVector<QPointF>& paperCorners,
                   bool paperDetected, bool pageAccepted);

    /// Updates the status label. Camera-state values also re-enable the
    /// camera menu actions; per-frame recognition values only change the
    /// text so they never disable "Tạm dừng"/"Tiếp tục" while the camera
    /// keeps running. `status` is a ScanStatus enumerator cast to int.
    void showStatus(int status);

    /// Appends a completed student to the results tree, expands the new
    /// student's per-question answers, collapses the others, scrolls to
    /// and selects the new item (spec §7.2). The "Không xác định" count
    /// is shown in red when it is greater than zero (spec §5.4, §7.2).
    void studentCompleted(const exam_scanner::core::StudentResult& student);

    /// Clears the results tree and resets the "Đã quét" counter.
    void clearCompletedStudents();

    /// Full results of the completed students, in completion order. The
    /// vector index matches the top-level row index in the results tree:
    /// both are appended in studentCompleted() and cleared together in
    /// clearCompletedStudents().
    const std::vector<exam_scanner::core::StudentResult>& completedStudents() const noexcept
    {
        return completedStudents_;
    }

    /// Acknowledged session reset (spec §10): clears the results tree,
    /// the scan counter and the current-student fields. Called by the
    /// composition root after the pipeline confirmed the new session.
    void sessionReset();

    /// Shows the loaded exam code ("Mã đề: <code>") and remembers the
    /// question count (shown as the label's tooltip).
    void setExamInfo(const QString& examCode, int questionCount);

    /// Stores the enumerated camera devices for the "Chọn camera" dialog.
    /// Parallel lists: descriptions shown to the operator, ids emitted
    /// back through cameraSelectRequested(). `currentDeviceId` is the
    /// camera currently in use; it is preselected in the dialog, so
    /// accepting the dialog without changing the selection keeps that
    /// camera instead of switching to the first one.
    void setCameraDevices(const QStringList& descriptions, const QStringList& ids,
                          const QString& currentDeviceId = QString());

    /// OCR mode: the pipeline read a new page's student info but is not
    /// confident enough (spec 4.2). Shows a modal dialog prefilled with
    /// the OCR guesses; the operator confirms or corrects the identity
    /// (identityConfirmed, tagged with `pageId`) or cancels
    /// (identityCancelled, the sheet must then be removed). Only one
    /// dialog exists at a time: a request arriving while a dialog is
    /// open replaces the queued one, so requests always apply to the
    /// page they were read from.
    void identityNeeded(int pageId, const QString& nameGuess, const QString& classGuess,
                        double confidence);

signals:
    /// The operator picked a camera in the "Chọn camera" dialog.
    void cameraSelectRequested(const QString& deviceId);
    /// "Camera > Tạm dừng" was triggered.
    void cameraPauseRequested();
    /// "Camera > Tiếp tục" was triggered.
    void cameraResumeRequested();
    /// "Camera > Dừng camera" was triggered: release the camera device
    /// without ending the session.
    void cameraStopRequested();
    /// "Camera > Kết nối lại camera" was triggered.
    void cameraReconnectRequested();
    /// "Tệp > Phiên làm việc mới" was confirmed by the operator. The
    /// results are cleared on the pipeline's sessionReset()
    /// acknowledgement, not here.
    void newSessionRequested();
    /// The operator picked an exam configuration file in
    /// "Tệp > Mở cấu hình đề thi…".
    void examConfigOpenRequested(const QString& filePath);
    /// Either student identity field changed.
    void studentIdentityChanged(const QString& name, const QString& className);
    /// The operator confirmed (possibly corrected) the identity the
    /// pipeline was not confident about. `pageId` identifies the page
    /// the dialog was opened for; the pipeline rejects stale ids.
    void identityConfirmed(int pageId, const QString& name, const QString& className);
    /// The operator cancelled the identity confirmation for `pageId`;
    /// the pipeline drops that pending page (the sheet must be removed).
    void identityCancelled(int pageId);
    /// "Tệp > Xuất kết quả" was confirmed with a destination file in the
    /// save dialog (spec 7.4). The destination is not opened by the UI.
    void exportResultsRequested(const QString& filePath);
    /// The results tree context menu's "Xuất chi tiết học sinh" action
    /// was confirmed with a destination file. `student` is a snapshot
    /// taken when the action was triggered, so a session reset while the
    /// menu or save dialog is open cannot swap in a different student.
    void exportStudentDetailRequested(const QString& filePath,
                                      exam_scanner::core::StudentResult student);

private:
    void createMenus();
    QWidget* createCameraArea();
    QWidget* createResultsArea();
    void showAboutDialog();
    void chooseCamera();
    void startNewSession();
    void exportResults();
    /// Results tree context menu: offers the detail export for a
    /// student row under `pos` (view coordinates of the results tree).
    void showResultsContextMenu(const QPoint& pos);
    void openExamConfig();
    void emitStudentIdentity();
    void updateScanCounter();
    /// Updates the camera menu actions from the camera state.
    void updateCameraActions();
    /// Shows the identity confirmation dialog for `request`; called
    /// with the queued request after the previous dialog closed.
    void showIdentityDialog();

    /// One queued identity-confirmation request.
    struct IdentityRequest {
        int pageId = 0;
        QString name;
        QString className;
        double confidence = 0.0;
    };

    PreviewWidget* preview_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QLineEdit* studentNameEdit_ = nullptr;
    QLineEdit* classNameEdit_ = nullptr;
    QLabel* examCodeLabel_ = nullptr;
    QLabel* scanCountLabel_ = nullptr;
    QTreeWidget* resultsTree_ = nullptr;

    QAction* pauseAction_ = nullptr;
    QAction* resumeAction_ = nullptr;
    QAction* stopAction_ = nullptr;
    QAction* reconnectAction_ = nullptr;

    /// Full results behind the results tree rows (same order and lifetime).
    std::vector<exam_scanner::core::StudentResult> completedStudents_;
    QStringList cameraDescriptions_;
    QStringList cameraIds_;
    /// Id of the camera in use (empty when none is known); preselected in
    /// the "Chọn camera" dialog.
    QString currentCameraId_;
    QString lastCompletedName_;
    int questionCount_ = 0;
    /// Last text-shown status (used to keep the completion message).
    ScanStatus currentStatus_ = ScanStatus::Idle;
    /// Camera control state, independent of per-frame recognition status.
    ScanStatus cameraState_ = ScanStatus::Idle;
    /// The identity dialog's request while it is shown.
    IdentityRequest activeIdentityRequest_;
    bool identityDialogActive_ = false;
    /// A request that arrived while the dialog was open; shown next.
    std::optional<IdentityRequest> queuedIdentityRequest_;
};

} // namespace exam_scanner::ui
