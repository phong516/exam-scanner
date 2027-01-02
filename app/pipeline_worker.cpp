#include "pipeline_worker.hpp"

#include <exam_scanner/capture/camera_source.hpp>
#include <exam_scanner/capture/sheet_image_source.hpp>
#include <exam_scanner/recognition/vietocr_text_recognizer.hpp>
#include <exam_scanner/session/scan_session.hpp>
#include <exam_scanner/ui/MainWindow.hpp>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <QMetaObject>
#include <QString>

#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <utility>

namespace exam_scanner::app {
namespace {

int statusFor(session::ScanOutcome::Kind kind)
{
    switch (kind) {
    case session::ScanOutcome::Kind::PageInProgress:
        return static_cast<int>(ui::ScanStatus::PaperInProgress);
    case session::ScanOutcome::Kind::DuplicatePage:
        return static_cast<int>(ui::ScanStatus::DuplicatePage);
    case session::ScanOutcome::Kind::PageUncertain:
        return static_cast<int>(ui::ScanStatus::PageUncertain);
    case session::ScanOutcome::Kind::PreprocessFailed:
        return static_cast<int>(ui::ScanStatus::PreprocessFailed);
    case session::ScanOutcome::Kind::RecognitionFailed:
        return static_cast<int>(ui::ScanStatus::RecognitionFailed);
    case session::ScanOutcome::Kind::StudentCompleted:
        return static_cast<int>(ui::ScanStatus::StudentCompleted);
    case session::ScanOutcome::Kind::IdentityNeeded:
        return static_cast<int>(ui::ScanStatus::IdentityNeeded);
    case session::ScanOutcome::Kind::NoPendingPage:
        // A confirmation raced a replaced page: nothing to show.
        return static_cast<int>(ui::ScanStatus::PaperInProgress);
    }
    return static_cast<int>(ui::ScanStatus::Idle);
}

} // namespace

PipelineWorker::PipelineWorker(QObject* parent)
    : QObject(parent)
{
}

PipelineWorker::~PipelineWorker()
{
    stopping_.store(true);
    if (source_) {
        source_->close();
        source_.reset();
    }
}

void PipelineWorker::setPendingConfig(const std::optional<ExamConfig>& config)
{
    std::lock_guard<std::mutex> lock(configMutex_);
    pendingConfig_ = config;
    configPending_ = true;
}

void PipelineWorker::setStudentIdentity(const QString& name, const QString& className)
{
    std::lock_guard<std::mutex> lock(identityMutex_);
    studentName_ = name.toStdString();
    studentClass_ = className.toStdString();
}

void PipelineWorker::setOcrModelDirectory(const QString& directory)
{
    std::lock_guard<std::mutex> lock(ocrMutex_);
    ocrModelDirectory_ = directory;
}

void PipelineWorker::initOcr()
{
    if (stopping_.load()) {
        return;
    }
    std::string directory;
    {
        std::lock_guard<std::mutex> lock(ocrMutex_);
        directory = ocrModelDirectory_.toStdString();
    }
    if (directory.empty()) {
        // No models configured: manual identity mode.
        return;
    }

    recognition::OcrError error;
    std::shared_ptr<const recognition::VietOcrTextRecognizer> loaded =
        recognition::VietOcrTextRecognizer::open(directory, error);
    if (!loaded) {
        emit ocrUnavailable(QString::fromStdString(error.message));
        return;
    }
    ocr_ = std::move(loaded);
    // The session picks the recognizer up on its next (re)build; rebuild
    // now so it is effective immediately.
    if (session_ && activeConfig_) {
        try {
            auto fresh = std::make_unique<session::ScanSession>(activeConfig_->key,
                                                                activeConfig_->layout);
            fresh->setIdentityRecognizer(ocr_);
            session_ = std::move(fresh);
        } catch (const std::exception& exception) {
            emit configError(QString::fromUtf8(exception.what()));
        }
    }
}

void PipelineWorker::confirmIdentity(int expectedPageId, const QString& name,
                                     const QString& className)
{
    if (stopping_.load() || !session_) {
        return;
    }
    session::StudentIdentity identity{name.toStdString(), className.toStdString()};
    const session::ScanOutcome outcome =
        session_->confirmIdentity(identity, expectedPageId);
    if (outcome.kind == session::ScanOutcome::Kind::NoPendingPage) {
        // A stale or empty confirmation: nothing to show; the dialog for
        // the page that IS pending is on its way (or already shown).
        return;
    }
    emit statusReady(statusFor(outcome.kind));
    if (outcome.kind == session::ScanOutcome::Kind::IdentityNeeded) {
        // The confirmation was rejected (blank identity): the page is
        // still pending, so re-open the dialog prefilled instead of
        // stranding the operator with a closed dialog.
        emit identityNeeded(outcome.pageId,
                            QString::fromStdString(outcome.identityGuess.name),
                            QString::fromStdString(outcome.identityGuess.className),
                            outcome.identityConfidence);
    }
    if (outcome.kind == session::ScanOutcome::Kind::StudentCompleted) {
        emit studentReady(outcome.student);
    }
}

void PipelineWorker::dropPendingPage(int expectedPageId)
{
    if (stopping_.load() || !session_) {
        return;
    }
    session_->dropPendingPage(expectedPageId);
}

void PipelineWorker::applyConfig()
{
    if (stopping_.load()) {
        return;
    }

    std::optional<ExamConfig> config;
    {
        std::lock_guard<std::mutex> lock(configMutex_);
        if (!configPending_) {
            return;
        }
        config = std::move(pendingConfig_);
        pendingConfig_.reset();
        configPending_ = false;
    }

    if (!config) {
        activeConfig_.reset();
        session_.reset();
        return;
    }

    try {
        auto rebuilt =
            std::make_unique<session::ScanSession>(config->key, config->layout);
        if (ocr_) {
            rebuilt->setIdentityRecognizer(ocr_);
        }
        session_ = std::move(rebuilt);
        activeConfig_ = std::move(config);
        emitSessionReset();
    } catch (const std::exception& exception) {
        // Drop everything rather than keep grading with the previous
        // session while the operator believes the new one is active.
        session_.reset();
        activeConfig_.reset();
        emit configError(QString::fromUtf8(exception.what()));
    }
}

void PipelineWorker::newSession()
{
    if (stopping_.load()) {
        return;
    }
    if (!activeConfig_) {
        session_.reset();
        return;
    }
    try {
        auto fresh = std::make_unique<session::ScanSession>(activeConfig_->key,
                                                            activeConfig_->layout);
        if (ocr_) {
            fresh->setIdentityRecognizer(ocr_);
        }
        session_ = std::move(fresh);
        emitSessionReset();
    } catch (const std::exception& exception) {
        session_.reset();
        activeConfig_.reset();
        emit configError(QString::fromUtf8(exception.what()));
    }
}

void PipelineWorker::emitSessionReset()
{
    emit sessionReset(
        activeConfig_ ? QString::fromStdString(activeConfig_->key.examCode) : QString(),
        activeConfig_ ? static_cast<int>(activeConfig_->layout.questions.size()) : 0);
}

void PipelineWorker::openDevice(const std::string& requestedDeviceId)
{
    // Remember the operator's selection before attempting to open, so
    // "Kết nối lại camera" retries what they chose even when opening
    // failed (spec 9).
    requestedDeviceId_ = requestedDeviceId;
    capture::CameraError error;
    std::unique_ptr<capture::CameraSource> opened =
        capture::CameraSource::open(requestedDeviceId_, error);
    if (!opened) {
        emit statusReady(static_cast<int>(ui::ScanStatus::CameraError));
        return;
    }

    source_ = std::move(opened);
    paused_ = false;
    ++generation_;
    emit statusReady(static_cast<int>(ui::ScanStatus::Running));
    schedulePump();
}

void PipelineWorker::openCamera(const QString& deviceId)
{
    if (stopping_.load()) {
        return;
    }
    emit statusReady(static_cast<int>(ui::ScanStatus::OpeningCamera));
    closeSource();
    openDevice(deviceId.toStdString());
}

void PipelineWorker::closeSource()
{
    ++generation_;
    paused_ = false;
    if (source_) {
        source_->close();
        source_.reset();
    }
}

void PipelineWorker::pauseCamera()
{
    if (stopping_.load() || !source_) {
        return;
    }
    paused_ = true;
    ++generation_;
    source_->setPaused(true);
    emit statusReady(static_cast<int>(ui::ScanStatus::Paused));
}

void PipelineWorker::resumeCamera()
{
    if (stopping_.load() || !source_) {
        return;
    }
    paused_ = false;
    source_->setPaused(false);
    ++generation_;
    emit statusReady(static_cast<int>(ui::ScanStatus::Running));
    schedulePump();
}

void PipelineWorker::stopCamera()
{
    if (stopping_.load()) {
        return;
    }
    // Release the device but keep the session (and any pending page).
    closeSource();
    emit statusReady(static_cast<int>(ui::ScanStatus::Idle));
}

void PipelineWorker::reopenCamera()
{
    if (stopping_.load()) {
        return;
    }
    // Reconnect is announced as Reconnecting (the UI has a dedicated
    // "Đang kết nối lại camera…" state); the device open itself reports
    // Running or CameraError when it finishes.
    emit statusReady(static_cast<int>(ui::ScanStatus::Reconnecting));
    closeSource();
    openDevice(requestedDeviceId_);
}

void PipelineWorker::stop()
{
    stopping_.store(true);
    closeSource();
    session_.reset();
    activeConfig_.reset();
    emit stopped();
}

void PipelineWorker::schedulePump()
{
    if (stopping_.load() || paused_ || !source_) {
        return;
    }
    const std::uint64_t generation = generation_;
    QMetaObject::invokeMethod(
        this, [this, generation] { pump(generation); }, Qt::QueuedConnection);
}

void PipelineWorker::pump(std::uint64_t generation)
{
    if (stopping_.load() || paused_ || generation != generation_ || !source_) {
        return;
    }

    const std::optional<capture::RawImage> frame = source_->next();
    if (stopping_.load() || generation != generation_) {
        return;
    }
    if (!frame) {
        const capture::CameraError error = source_->lastError();
        source_.reset();
        paused_ = false;
        ++generation_;
        emit cameraExhausted(error.ok() ? QString()
                                        : QString::fromStdString(error.message));
        return;
    }

    processFrame(*frame);

    if (stopping_.load() || paused_ || generation != generation_ || !source_) {
        return;
    }
    schedulePump();
}

void PipelineWorker::processFrame(const capture::RawImage& frame)
{
    if (frame.image.empty() || frame.image.cols <= 0 || frame.image.rows <= 0) {
        return;
    }

    cv::Mat rgb;
    switch (frame.image.channels()) {
    case 3:
        cv::cvtColor(frame.image, rgb, cv::COLOR_BGR2RGB);
        break;
    case 1:
        cv::cvtColor(frame.image, rgb, cv::COLOR_GRAY2RGB);
        break;
    case 4:
        cv::cvtColor(frame.image, rgb, cv::COLOR_BGRA2RGB);
        break;
    default:
        return;
    }
    if (rgb.empty() || rgb.cols <= 0 || rgb.rows <= 0) {
        return;
    }

    const QImage preview(rgb.data, rgb.cols, rgb.rows,
                         static_cast<qsizetype>(rgb.step), QImage::Format_RGB888);
    if (preview.isNull()) {
        return;
    }
    const QImage ownedPreview = preview.copy();

    if (!session_) {
        // No exam config yet: show the live preview without page analysis.
        emit frameReady(ownedPreview, QVector<QPointF>(), false, false);
        return;
    }

    std::string studentName;
    std::string studentClass;
    {
        std::lock_guard<std::mutex> lock(identityMutex_);
        studentName = studentName_;
        studentClass = studentClass_;
    }

    // OCR identity mode reads the student info from the page itself
    // (spec 4.2); without the models the operator's fields supply it.
    const session::ScanOutcome outcome = ocr_
        ? session_->processFrame(frame.image)
        : session_->processFrame(frame.image, studentName, studentClass);

    const bool paperDetected =
        outcome.kind != session::ScanOutcome::Kind::PreprocessFailed;
    const double columns = static_cast<double>(frame.image.cols);
    const double rows = static_cast<double>(frame.image.rows);

    QVector<QPointF> corners;
    corners.reserve(static_cast<qsizetype>(outcome.paperCorners.size()));
    for (const session::PaperCorner& corner : outcome.paperCorners) {
        if (paperDetected && columns > 0.0 && rows > 0.0) {
            corners.append(QPointF(static_cast<double>(corner.x) / columns,
                                   static_cast<double>(corner.y) / rows));
        } else {
            corners.append(QPointF(0.0, 0.0));
        }
    }

    const bool pageAccepted =
        outcome.kind == session::ScanOutcome::Kind::StudentCompleted
        && outcome.student.uncertainCount() == 0
        && outcome.student.invalidCount() == 0;

    emit frameReady(ownedPreview, corners, paperDetected, pageAccepted);
    emit statusReady(statusFor(outcome.kind));
    if (outcome.kind == session::ScanOutcome::Kind::IdentityNeeded) {
        emit identityNeeded(outcome.pageId,
                            QString::fromStdString(outcome.identityGuess.name),
                            QString::fromStdString(outcome.identityGuess.className),
                            outcome.identityConfidence);
    }
    if (outcome.kind == session::ScanOutcome::Kind::StudentCompleted) {
        emit studentReady(outcome.student);
    }
}

} // namespace exam_scanner::app
