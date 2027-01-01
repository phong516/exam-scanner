#pragma once

#include "exam_config.hpp"
#include "metatypes.hpp"

#include <exam_scanner/core/result.hpp>

#include <QImage>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QVector>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace exam_scanner::capture {
class CameraSource;
struct RawImage;
} // namespace exam_scanner::capture

namespace exam_scanner::recognition {
class VietOcrTextRecognizer;
} // namespace exam_scanner::recognition

namespace exam_scanner::session {
class ScanSession;
} // namespace exam_scanner::session

namespace exam_scanner::app {

/// Pipeline worker object living on the pipeline QThread (owned by
/// ScanController). It is the only place besides capture that touches
/// cv::Mat: it opens/closes the camera, feeds frames to the ScanSession
/// and converts preview frames + normalized paper corners into Qt types
/// for the UI thread.
///
/// Camera open/reopen happen on this object's thread because they block
/// briefly (waiting for the first frame); all results are announced back
/// through signals delivered with queued connections. Frames are pumped
/// one at a time through the worker thread's event loop, so control
/// slots (pause, resume, close, stop, applyConfig) run between frames.
///
/// Thread-safety:
///  - setPendingConfig() and setStudentIdentity() are called from the
///    controller (UI) thread and protected by mutexes; config changes
///    are applied on the worker thread by the queued applyConfig() slot.
///  - stop() is a queued slot that runs on the worker thread; it closes
///    the camera, drops the session and emits stopped(), after which the
///    controller quits and joins the thread.
class PipelineWorker : public QObject {
    Q_OBJECT

public:
    explicit PipelineWorker(QObject* parent = nullptr);
    ~PipelineWorker() override;

    /// Stores the configuration for the next applyConfig() call. Called
    /// from any thread; never touches the session directly.
    void setPendingConfig(const std::optional<ExamConfig>& config);

    /// Updates the current student identity used for subsequent frames.
    /// Thread-safe; called from the controller when the operator types.
    void setStudentIdentity(const QString& name, const QString& className);

    /// Stores the OCR model directory for the next initOcr() call
    /// (model loading blocks for ~1 s, so it happens on the worker
    /// thread). Empty disables OCR identity mode. Thread-safe.
    void setOcrModelDirectory(const QString& directory);

public slots:
    /// Rebuilds the ScanSession from the pending configuration on the
    /// worker thread. A construction failure (defensive: the loader
    /// already validated the config) is reported through configError().
    void applyConfig();

    /// Rebuilds an empty ScanSession with the active configuration (new
    /// session: clears page tracking and completion stats).
    void newSession();

    /// Opens the camera with `deviceId` (empty = system default) on the
    /// worker thread. Emits statusReady(OpeningCamera) while the device
    /// is being opened (this blocks briefly), then statusReady(Running)
    /// on success or statusReady(CameraError) on failure.
    void openCamera(const QString& deviceId);

    /// Pauses frame delivery without treating it as a camera error.
    /// Emits statusReady(Paused) only when a source exists to pause.
    void pauseCamera();

    /// Resumes frame delivery after pauseCamera(). Emits
    /// statusReady(Running) only when a source exists to resume.
    void resumeCamera();

    /// Releases the camera device and emits statusReady(Idle). The
    /// session and any pending page are kept, so the operator can stop
    /// the camera mid-confirmation and reopen it later with openCamera().
    void stopCamera();

    /// Closes the current camera handle and reopens the last selected
    /// device (PROJECT_SPEC.md §9). Emits statusReady(Reconnecting)
    /// while reopening, then Running/CameraError from the open itself.
    void reopenCamera();

    /// Stops all work: closes the camera, drops the session and emits
    /// stopped() so the controller can quit and join the thread.
    void stop();

    /// Loads the VietOCR models from the stored directory and switches
    /// the session into OCR identity mode (spec 4.2). A failure emits
    /// ocrUnavailable() and the pipeline falls back to the manual
    /// identity fields.
    void initOcr();

    /// Grades the pending page with the operator-confirmed identity
    /// (OCR mode or a blank manual identity parked for confirmation).
    /// `expectedPageId` comes from the IdentityNeeded outcome; a stale
    /// confirmation (a different page became pending) is rejected by
    /// the session without touching it. When the session rejects the
    /// identity as blank/whitespace-only, the page stays pending and
    /// identityNeeded() is re-emitted so the dialog can reopen.
    void confirmIdentity(int expectedPageId, const QString& name, const QString& className);

    /// Drops the pending page (the operator cancelled the confirmation
    /// and will remove the sheet). `expectedPageId` guards against
    /// stale cancellations the same way.
    void dropPendingPage(int expectedPageId);

signals:
    /// Latest preview frame (RGB) with the four paper corners normalized
    /// to [0,1] in TL, TR, BR, BL order (zeroed when !paperDetected).
    /// `pageAccepted` is true only for a completed page with no
    /// uncertain and no invalid answers (green border, spec §4.3);
    /// confidently unanswered questions stay green.
    void frameReady(const QImage& frame, const QVector<QPointF>& paperCorners,
                    bool paperDetected, bool pageAccepted);

    /// Status change; the int is a ui::ScanStatus enumerator.
    void statusReady(int status);

    /// A student was completed; emitted after statusReady(StudentCompleted).
    void studentReady(const exam_scanner::core::StudentResult& student);

    /// The running camera stopped delivering frames (device error or the
    /// no-frame stall deadline). The session and its data are kept.
    void cameraExhausted(const QString& errorMessage);

    /// Defensive report when rebuilding the ScanSession failed. The old
    /// session is dropped, so no grading can continue with stale data.
    void configError(const QString& message);

    /// Acknowledged (re)build of the ScanSession, from applyConfig() or
    /// newSession(): the composition root clears the results and shows
    /// the exam info only after this, so in-flight completions of the
    /// previous session cannot land in the new one.
    void sessionReset(const QString& examCode, int questionCount);

    /// A page's student identity needs the operator: an OCR read that
    /// was not confident enough (spec 4.2) or a blank manual identity
    /// waiting for confirmation. The operator must confirm or cancel;
    /// on a blank/whitespace rejection this signal re-fires so the
    /// confirmation dialog reopens prefilled.
    void identityNeeded(int pageId, const QString& nameGuess, const QString& classGuess,
                        double confidence);

    /// OCR mode: the models could not be loaded; the pipeline falls
    /// back to the manual identity fields.
    void ocrUnavailable(const QString& message);

    /// Emitted by stop() after the camera and session were released.
    void stopped();

private:
    void openDevice(const std::string& deviceId);
    void closeSource();
    void schedulePump();
    void pump(std::uint64_t generation);
    void processFrame(const capture::RawImage& frame);
    void emitSessionReset();

    std::unique_ptr<capture::CameraSource> source_;
    std::unique_ptr<session::ScanSession> session_;
    /// The device the operator last selected ("" = default). Reconnect
    /// retries this, even when opening it failed (spec §9).
    std::string requestedDeviceId_;
    std::optional<ExamConfig> activeConfig_;

    std::mutex configMutex_;
    std::optional<ExamConfig> pendingConfig_;
    bool configPending_ = false;

    std::mutex identityMutex_;
    std::string studentName_;
    std::string studentClass_;

    std::mutex ocrMutex_;
    QString ocrModelDirectory_;
    std::shared_ptr<const recognition::VietOcrTextRecognizer> ocr_;

    std::uint64_t generation_ = 0;
    bool paused_ = false;
    std::atomic<bool> stopping_{false};
};

} // namespace exam_scanner::app
