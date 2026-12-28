#pragma once

#include "exam_config.hpp"

#include <exam_scanner/core/result.hpp>

#include <QObject>
#include <QString>

#include <optional>

class QThread;

namespace exam_scanner::ui {
class MainWindow;
}

namespace exam_scanner::app {

class AppSettings;
class CompletionSounds;
class PipelineWorker;

/// Composition-root controller (docs/ARCHITECTURE.md §4.2, §6).
///
/// Lives on the UI thread, owns the pipeline QThread and its
/// PipelineWorker, and connects the MainWindow's request signals to the
/// worker's queued slots. It forwards the worker's results back to the
/// window through queued connections. The UI thread never blocks on
/// camera or image work.
class ScanController : public QObject {
    Q_OBJECT

public:
    /// `settings` (owned by main) remembers the selected camera and the
    /// last loaded exam-config path (M7b, ARCHITECTURE 4.7).
    explicit ScanController(ui::MainWindow& window, AppSettings& settings,
                            QObject* parent = nullptr);
    ~ScanController() override;

    /// Starts the pipeline thread, applies `config` (if any), pushes the
    /// exam info to the window and enumerates cameras for the UI.
    /// `ocrModelDirectory` enables OCR identity (spec 4.2) when it points
    /// at the VietOCR models; empty keeps manual identity entry.
    /// When the remembered camera is among the enumerated devices it is
    /// opened automatically (fixed-camera station behaviour).
    void start(const std::optional<ExamConfig>& config, const QString& ocrModelDirectory);

    /// Loads an exam configuration file on the UI thread and, on success,
    /// pushes it to the window and applies it on the worker. On failure a
    /// critical message box shows the loader's diagnostic.
    void openConfigFile(const QString& filePath);

    /// Stops the worker, joins the pipeline thread and deletes it.
    /// Idempotent; call before destroying the window.
    void shutdown();

private slots:
    void onCameraSelectRequested(const QString& deviceId);
    void onCameraPauseRequested();
    void onCameraResumeRequested();
    void onCameraStopRequested();
    void onCameraReconnectRequested();
    void onNewSessionRequested();
    void onExamConfigOpenRequested(const QString& filePath);
    void onStudentIdentityChanged(const QString& name, const QString& className);
    /// "Tệp > Xuất kết quả": writes the summary CSV of the completed
    /// students to `filePath` on the UI thread (spec 7.4).
    void onExportResultsRequested(const QString& filePath);
    /// Results tree context menu: writes the detail CSV of the snapshotted
    /// `student` to `filePath` on the UI thread (spec 7.4).
    void onExportStudentDetailRequested(const QString& filePath,
                                        exam_scanner::core::StudentResult student);
    /// The camera stopped delivering frames (error or stall). The
    /// session and its data are kept; the operator reconnects.
    void onCameraExhausted();
    void onConfigError(const QString& message);
    /// A student was finalized: play the confirmation sound (spec §4.3)
    /// and forward the result to the window.
    void onStudentReady(const exam_scanner::core::StudentResult& student);
    /// The worker confirmed a (re)built session: update the exam info
    /// and clear the results only now, so completions still in flight
    /// cannot land in the new session.
    void onSessionReset(const QString& examCode, int questionCount);
    /// The operator confirmed (or corrected) the identity the OCR was
    /// not confident about; `pageId` identifies the page the dialog
    /// was opened for (stale ids are rejected by the pipeline).
    void onIdentityConfirmed(int pageId, const QString& name, const QString& className);
    /// The operator cancelled the identity confirmation for `pageId`.
    void onIdentityCancelled(int pageId);
    /// The VietOCR models could not be loaded; identity entry stays
    /// manual (the fields are always visible).
    void onOcrUnavailable(const QString& message);

private:
    void ensureWorker();

    ui::MainWindow* window_ = nullptr;
    AppSettings* settings_ = nullptr;
    QThread* thread_ = nullptr;
    PipelineWorker* worker_ = nullptr;
    CompletionSounds* sounds_ = nullptr;
    std::optional<ExamConfig> config_;
    QString identityName_;
    QString identityClass_;
    bool shutdownDone_ = false;
};

} // namespace exam_scanner::app
