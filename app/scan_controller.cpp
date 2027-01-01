#include "scan_controller.hpp"

#include "app_settings.hpp"
#include "pipeline_worker.hpp"
#include "sound.hpp"

#include <exam_scanner/capture/camera_source.hpp>
#include <exam_scanner/exporter/csv_export.hpp>
#include <exam_scanner/ui/MainWindow.hpp>

#include <QDebug>
#include <QMessageBox>
#include <QMetaObject>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QThread>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace exam_scanner::app {
namespace {

/// QString -> std::filesystem::path without losing Unicode on Windows:
/// the narrow std::string constructor would use the ANSI codepage.
std::filesystem::path toFilePath(const QString& filePath)
{
#if defined(_WIN32)
    return std::filesystem::path(filePath.toStdWString());
#else
    return std::filesystem::path(filePath.toStdString()); // UTF-8 native on Linux
#endif
}

/// Vietnamese user-facing text for an export failure code; the English
/// diagnostic goes to the log, never into the dialog.
QString exportErrorMessage(exporter::ExportErrorCode code)
{
    switch (code) {
    case exporter::ExportErrorCode::CannotOpenFile:
        return ScanController::tr("Không mở được tệp để ghi.");
    case exporter::ExportErrorCode::WriteFailed:
        return ScanController::tr("Không ghi được tệp.");
    case exporter::ExportErrorCode::NothingToExport:
        return ScanController::tr("Chưa có học sinh nào hoàn thành.");
    case exporter::ExportErrorCode::None:
        break;
    }
    return QString();
}

} // namespace

ScanController::ScanController(ui::MainWindow& window, AppSettings& settings,
                               QObject* parent)
    : QObject(parent)
    , window_(&window)
    , settings_(&settings)
    , sounds_(new CompletionSounds(this))
{
    connect(window_, &ui::MainWindow::cameraSelectRequested,
            this, &ScanController::onCameraSelectRequested);
    connect(window_, &ui::MainWindow::cameraPauseRequested,
            this, &ScanController::onCameraPauseRequested);
    connect(window_, &ui::MainWindow::cameraResumeRequested,
            this, &ScanController::onCameraResumeRequested);
    connect(window_, &ui::MainWindow::cameraStopRequested,
            this, &ScanController::onCameraStopRequested);
    connect(window_, &ui::MainWindow::cameraReconnectRequested,
            this, &ScanController::onCameraReconnectRequested);
    connect(window_, &ui::MainWindow::newSessionRequested,
            this, &ScanController::onNewSessionRequested);
    connect(window_, &ui::MainWindow::examConfigOpenRequested,
            this, &ScanController::onExamConfigOpenRequested);
    connect(window_, &ui::MainWindow::studentIdentityChanged,
            this, &ScanController::onStudentIdentityChanged);
    connect(window_, &ui::MainWindow::identityConfirmed,
            this, &ScanController::onIdentityConfirmed);
    connect(window_, &ui::MainWindow::identityCancelled,
            this, &ScanController::onIdentityCancelled);
    connect(window_, &ui::MainWindow::exportResultsRequested,
            this, &ScanController::onExportResultsRequested);
    connect(window_, &ui::MainWindow::exportStudentDetailRequested,
            this, &ScanController::onExportStudentDetailRequested);
}

ScanController::~ScanController()
{
    shutdown();
}

void ScanController::ensureWorker()
{
    if (worker_ != nullptr) {
        return;
    }

    // Deliberately unparented: shutdown() is the only deleter. Parenting
    // the thread to the controller would let ~QObject destroy a still
    // running QThread, which Qt treats as a fatal error.
    thread_ = new QThread();
    worker_ = new PipelineWorker();
    worker_->moveToThread(thread_);

    connect(worker_, &PipelineWorker::frameReady, window_,
            &ui::MainWindow::showFrame, Qt::QueuedConnection);
    connect(worker_, &PipelineWorker::statusReady, window_,
            &ui::MainWindow::showStatus, Qt::QueuedConnection);
    connect(worker_, &PipelineWorker::studentReady, this,
            &ScanController::onStudentReady, Qt::QueuedConnection);
    connect(worker_, &PipelineWorker::sessionReset, this,
            &ScanController::onSessionReset, Qt::QueuedConnection);
    connect(worker_, &PipelineWorker::identityNeeded, window_,
            &ui::MainWindow::identityNeeded, Qt::QueuedConnection);
    connect(worker_, &PipelineWorker::ocrUnavailable, this,
            &ScanController::onOcrUnavailable, Qt::QueuedConnection);
    connect(worker_, &PipelineWorker::cameraExhausted, this,
            &ScanController::onCameraExhausted, Qt::QueuedConnection);
    connect(worker_, &PipelineWorker::configError, this,
            &ScanController::onConfigError, Qt::QueuedConnection);
    // Called from the worker thread when stop() finished: quit the thread's
    // event loop so shutdown()'s wait() can return.
    connect(worker_, &PipelineWorker::stopped, thread_, &QThread::quit,
            Qt::DirectConnection);

    thread_->start();
}

void ScanController::start(const std::optional<ExamConfig>& config,
                           const QString& ocrModelDirectory)
{
    ensureWorker();
    worker_->setStudentIdentity(identityName_, identityClass_);
    worker_->setOcrModelDirectory(ocrModelDirectory);
    // Queued in order: the models load (worker thread, ~1 s) before the
    // session is built, so the first frame is already in OCR mode.
    QMetaObject::invokeMethod(worker_, "initOcr", Qt::QueuedConnection);

    if (config) {
        config_ = *config;
        // The worker acknowledges with sessionReset(), which is what
        // shows the exam info; nothing is pushed optimistically here.
        worker_->setPendingConfig(config_);
        QMetaObject::invokeMethod(worker_, "applyConfig", Qt::QueuedConnection);
    } else {
        config_.reset();
    }

    const std::vector<capture::CameraDevice> devices = capture::listCameras();
    QStringList descriptions;
    QStringList ids;
    for (const capture::CameraDevice& device : devices) {
        descriptions.append(QString::fromStdString(device.description));
        ids.append(QString::fromStdString(device.id));
    }
    // Fixed-camera station (ARCHITECTURE 4.7): reconnect the camera the
    // operator last selected when it is still present. Queued after
    // initOcr/applyConfig above; a missing device leaves the app Idle.
    const QString rememberedId = settings_->cameraDeviceId();
    // Pass the remembered device so the camera dialog preselects it.
    window_->setCameraDevices(descriptions, ids, rememberedId);

    if (!rememberedId.isEmpty() && ids.contains(rememberedId)) {
        QMetaObject::invokeMethod(worker_, "openCamera", Qt::QueuedConnection,
                                  Q_ARG(QString, rememberedId));
    }
}

void ScanController::openConfigFile(const QString& filePath)
{
    ExamConfigError error;
    const std::optional<ExamConfig> loaded = loadExamConfig(filePath, error);
    if (!loaded) {
        // English diagnostics go to the log only; the dialog stays
        // Vietnamese (spec 1: all user-facing text is Vietnamese).
        qWarning().noquote() << "ScanController: exam config load failed:"
                             << QString::fromStdString(error.message);
        QMessageBox::critical(window_, tr("Lỗi cấu hình đề thi"),
                              tr("Không nạp được cấu hình đề thi."));
        return;
    }

    // The worker acknowledges a successful rebuild with sessionReset():
    // only then are the exam info and the results updated, so a
    // completion still in flight cannot land in the new exam.
    config_ = *loaded;
    // Only a successfully loaded config becomes the remembered one, so
    // a typo in the open dialog never replaces a working path.
    settings_->setLastExamConfigPath(filePath);
    if (worker_ != nullptr) {
        worker_->setPendingConfig(config_);
        QMetaObject::invokeMethod(worker_, "applyConfig", Qt::QueuedConnection);
    }
}

void ScanController::shutdown()
{
    if (shutdownDone_) {
        return;
    }
    shutdownDone_ = true;

    if (worker_ != nullptr) {
        QMetaObject::invokeMethod(worker_, "stop", Qt::QueuedConnection);
    }

    if (thread_ != nullptr) {
        if (QThread::currentThread() != thread_) {
            // Bounded join: the worker's stop slot cannot run while a
            // pump blocks inside CameraSource::next() (the source's
            // stall deadline bounds that, but a hard hang must not take
            // the whole process down). If the thread still will not
            // stop, leak worker and thread on purpose: the thread is not
            // a QObject child of anything (see ensureWorker()), so it is
            // truly orphaned here and nothing will delete it while it
            // runs — a running QThread must never be destroyed, Qt makes
            // that a fatal error. The process is exiting and the OS
            // reclaims both.
            if (!thread_->wait(5000)) {
                qWarning("ScanController: the pipeline thread did not stop "
                         "within 5 s; leaving it to process exit");
                worker_ = nullptr;
                thread_ = nullptr;
                return;
            }
        }
        delete worker_;
        worker_ = nullptr;
        delete thread_;
        thread_ = nullptr;
    } else if (worker_ != nullptr) {
        delete worker_;
        worker_ = nullptr;
    }
}

void ScanController::onCameraSelectRequested(const QString& deviceId)
{
    // Remember the operator's choice before opening it so the next launch
    // reconnects the same camera (ARCHITECTURE 4.7).
    settings_->setCameraDeviceId(deviceId);
    if (worker_ == nullptr) {
        return;
    }
    QMetaObject::invokeMethod(worker_, "openCamera", Qt::QueuedConnection,
                              Q_ARG(QString, deviceId));
}

void ScanController::onCameraPauseRequested()
{
    // The worker is the sole source of status truth: it emits Paused
    // only when a source exists to pause, so the UI never sticks on an
    // optimistic state.
    if (worker_ != nullptr) {
        QMetaObject::invokeMethod(worker_, "pauseCamera", Qt::QueuedConnection);
    }
}

void ScanController::onCameraResumeRequested()
{
    if (worker_ != nullptr) {
        QMetaObject::invokeMethod(worker_, "resumeCamera", Qt::QueuedConnection);
    }
}

void ScanController::onCameraStopRequested()
{
    // Releases the camera device; the worker reports Idle and keeps the
    // session and any pending page for a later reopen.
    if (worker_ != nullptr) {
        QMetaObject::invokeMethod(worker_, "stopCamera", Qt::QueuedConnection);
    }
}

void ScanController::onCameraReconnectRequested()
{
    // The worker emits Reconnecting immediately, then Running or
    // CameraError once the device actually reopens.
    if (worker_ != nullptr) {
        QMetaObject::invokeMethod(worker_, "reopenCamera", Qt::QueuedConnection);
    }
}

void ScanController::onNewSessionRequested()
{
    if (worker_ != nullptr) {
        QMetaObject::invokeMethod(worker_, "newSession", Qt::QueuedConnection);
    }
}

void ScanController::onExamConfigOpenRequested(const QString& filePath)
{
    openConfigFile(filePath);
}

void ScanController::onStudentIdentityChanged(const QString& name, const QString& className)
{
    identityName_ = name;
    identityClass_ = className;
    if (worker_ != nullptr) {
        worker_->setStudentIdentity(name, className);
    }
}

void ScanController::onExportResultsRequested(const QString& filePath)
{
    // Small files and an operator-driven action: writing on the UI
    // thread keeps the export free of cross-thread lifetime concerns.
    const exporter::ExportError error = exporter::writeStudentsCsv(
        toFilePath(filePath), window_->completedStudents());
    if (!error.ok()) {
        qWarning().noquote() << "ScanController: CSV export failed:"
                             << QString::fromStdString(error.message);
        QMessageBox::warning(window_, tr("Xuất kết quả"),
                             exportErrorMessage(error.code));
        return;
    }
    window_->statusBar()->showMessage(
        tr("Đã xuất kết quả ra %1.").arg(filePath), 5000);
}

void ScanController::onExportStudentDetailRequested(const QString& filePath,
                                                    exam_scanner::core::StudentResult student)
{
    const exporter::ExportError error =
        exporter::writeStudentDetailCsv(toFilePath(filePath), student);
    if (!error.ok()) {
        qWarning().noquote() << "ScanController: student detail export failed:"
                             << QString::fromStdString(error.message);
        QMessageBox::warning(window_, tr("Xuất chi tiết học sinh"),
                             exportErrorMessage(error.code));
        return;
    }
    window_->statusBar()->showMessage(
        tr("Đã xuất chi tiết học sinh ra %1.").arg(filePath), 5000);
}

void ScanController::onCameraExhausted()
{
    // Exhaustion is always a camera-side event now: the worker never
    // closes sources on request, so it means the device failed or
    // stalled. The session and its data are kept (spec 9).
    window_->showStatus(static_cast<int>(ui::ScanStatus::CameraError));
}

void ScanController::onConfigError(const QString& message)
{
    // The worker reports an English exception diagnostic: log it, keep
    // the dialog Vietnamese (spec 1).
    qWarning().noquote() << "ScanController: exam config rejected:" << message;
    QMessageBox::critical(window_, tr("Lỗi cấu hình đề thi"),
                          tr("Không nạp được cấu hình đề thi."));
}

void ScanController::onStudentReady(const exam_scanner::core::StudentResult& student)
{
    sounds_->playStudentCompleted();
    window_->studentCompleted(student);
}

void ScanController::onSessionReset(const QString& examCode, int questionCount)
{
    window_->setExamInfo(examCode, questionCount);
    window_->sessionReset();
    // A stale export message must not outlive the session it referred to.
    window_->statusBar()->showMessage(QString());
}

void ScanController::onIdentityConfirmed(int pageId, const QString& name,
                                         const QString& className)
{
    if (worker_ != nullptr) {
        QMetaObject::invokeMethod(worker_, "confirmIdentity", Qt::QueuedConnection,
                                  Q_ARG(int, pageId), Q_ARG(QString, name),
                                  Q_ARG(QString, className));
    }
}

void ScanController::onIdentityCancelled(int pageId)
{
    if (worker_ != nullptr) {
        QMetaObject::invokeMethod(worker_, "dropPendingPage", Qt::QueuedConnection,
                                  Q_ARG(int, pageId));
    }
}

void ScanController::onOcrUnavailable(const QString& message)
{
    // English diagnostic from the OCR loader: log only, Vietnamese dialog.
    qWarning().noquote() << "ScanController: OCR models unavailable:" << message;
    QMessageBox::warning(
        window_, tr("Nhận dạng ký tự"),
        tr("Không nạp được mô hình nhận dạng ký tự — thông tin học sinh "
           "sẽ được nhập thủ công."));
}

} // namespace exam_scanner::app
