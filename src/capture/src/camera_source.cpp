#include <exam_scanner/capture/camera_source.hpp>

#include "camera_worker.hpp"

#include <QtMultimedia/QCameraDevice>
#include <QtMultimedia/QMediaDevices>

#include <QByteArray>
#include <QCoreApplication>
#include <QList>
#include <QMetaObject>
#include <QObject>
#include <QString>
#include <QThread>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::capture {

namespace {

/// How long open() waits for the camera's first frame before reporting
/// CameraFailed.
constexpr auto kFirstFrameTimeout = std::chrono::seconds(3);

} // namespace

struct CameraSource::Impl {
    /// State shared between the camera worker thread and the caller's
    /// thread, protected by `mutex`.
    struct State {
        std::mutex mutex;
        std::condition_variable changed;
        /// Latest BGR frame; empty until the first frame is stored.
        cv::Mat latestFrame;
        /// Incremented for every stored frame; 0 means none yet.
        std::uint64_t serial = 0;
        /// Serial of the frame most recently returned by next().
        std::uint64_t lastReturnedSerial = 0;
        bool paused = false;
        bool closed = false;
        CameraError error;
        /// Index assigned to the next frame returned by next().
        int nextFrameIndex = 0;
    };

    State state;
    /// "camera: <name>"; immutable after open() succeeds.
    std::string describeText;
    /// Resolved device identifier; immutable after open() succeeds.
    std::string deviceId;
    QThread* thread = nullptr;
    CameraWorker* worker = nullptr;
    bool shutDown = false;

    ~Impl() { shutdownCamera(); }

    /// Stores the newest frame on the worker thread; older frames are
    /// simply overwritten (only the latest frame is kept).
    void publishFrame(cv::Mat frame);
    /// Records a camera failure on the worker thread and exhausts the
    /// source.
    void publishError(const QString& message);
    /// Marks the source exhausted and wakes every waiter.
    void markClosed();
    /// Stops the camera thread. Idempotent; called by close().
    void shutdownCamera();
};

void CameraSource::Impl::publishFrame(cv::Mat frame)
{
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.closed) {
            return;
        }
        state.latestFrame = std::move(frame);
        ++state.serial;
    }
    state.changed.notify_all();
}

void CameraSource::Impl::publishError(const QString& message)
{
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if (!state.closed) {
            state.closed = true;
            state.error.code = CameraErrorCode::CameraFailed;
            state.error.message = message.toStdString();
        }
    }
    state.changed.notify_all();
}

void CameraSource::Impl::markClosed()
{
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.closed = true;
    }
    state.changed.notify_all();
}

void CameraSource::Impl::shutdownCamera()
{
    if (shutDown) {
        return;
    }
    shutDown = true;

    QThread* const threadToStop = thread;
    CameraWorker* const workerToDelete = worker;
    thread = nullptr;
    worker = nullptr;
    if (threadToStop == nullptr) {
        delete workerToDelete;
        return;
    }

    if (threadToStop->isRunning()) {
        if (workerToDelete != nullptr) {
            // The worker stops the camera and deletes itself on its own
            // thread; quitting the loop when it is gone lets wait() return
            // only after the camera objects were destroyed on that thread.
            // DirectConnection because threadToStop lives on this thread.
            QObject::connect(workerToDelete, &QObject::destroyed, threadToStop,
                             &QThread::quit, Qt::DirectConnection);
            QMetaObject::invokeMethod(
                workerToDelete,
                [workerToDelete] {
                    workerToDelete->stop();
                    workerToDelete->deleteLater();
                },
                Qt::QueuedConnection);
        } else {
            threadToStop->quit();
        }
        threadToStop->wait();
    } else {
        // The thread never started: the worker has no running event loop,
        // so delete it directly.
        delete workerToDelete;
    }
    delete threadToStop;
}

std::vector<CameraDevice> listCameras()
{
    std::vector<CameraDevice> cameras;
    if (QCoreApplication::instance() == nullptr) {
        return cameras;
    }
    const QList<QCameraDevice> devices = QMediaDevices::videoInputs();
    cameras.reserve(static_cast<std::size_t>(devices.size()));
    for (const QCameraDevice& device : devices) {
        CameraDevice entry;
        entry.id = device.id().toStdString();
        entry.description = device.description().toStdString();
        cameras.push_back(std::move(entry));
    }
    return cameras;
}

std::unique_ptr<CameraSource> CameraSource::open(const std::string& deviceId,
                                                 CameraError& error)
{
    error = CameraError{};

    if (QCoreApplication::instance() == nullptr) {
        error.code = CameraErrorCode::CameraFailed;
        error.message = "a QCoreApplication must exist before opening a camera";
        return nullptr;
    }

    QCameraDevice device;
    if (deviceId.empty()) {
        device = QMediaDevices::defaultVideoInput();
        if (device.isNull()) {
            error.code = CameraErrorCode::DeviceNotFound;
            error.message = "no camera device is available";
            return nullptr;
        }
    } else {
        const QByteArray wanted = QByteArray::fromStdString(deviceId);
        const QList<QCameraDevice> devices = QMediaDevices::videoInputs();
        for (const QCameraDevice& candidate : devices) {
            if (candidate.id() == wanted) {
                device = candidate;
                break;
            }
        }
        if (device.isNull()) {
            error.code = CameraErrorCode::DeviceNotFound;
            error.message = "camera device not found: " + deviceId;
            return nullptr;
        }
    }

    QString displayName = device.description().trimmed();
    if (displayName.isEmpty()) {
        displayName = QString::fromUtf8(device.id());
    }
    if (displayName.isEmpty()) {
        displayName = QStringLiteral("camera");
    }

    auto impl = std::make_unique<Impl>();
    impl->describeText = "camera: " + displayName.toStdString();
    impl->deviceId = device.id().toStdString();

    Impl* const rawImpl = impl.get();
    impl->worker = new CameraWorker(
        device,
        [rawImpl](cv::Mat frame) { rawImpl->publishFrame(std::move(frame)); },
        [rawImpl](const QString& message) { rawImpl->publishError(message); });
    impl->thread = new QThread();
    impl->worker->moveToThread(impl->thread);
    impl->thread->start();
    QMetaObject::invokeMethod(
        impl->worker, [worker = impl->worker] { worker->start(); }, Qt::QueuedConnection);

    // Wait for the camera to prove it is streaming: either the first frame
    // arrives or the worker reports an error and closes the source.
    Impl::State& state = impl->state;
    std::unique_lock<std::mutex> lock(state.mutex);
    const bool ready = state.changed.wait_for(
        lock, kFirstFrameTimeout,
        [&state] { return state.serial > 0 || state.closed; });
    const bool failed = state.closed;
    CameraError failure = state.error;
    lock.unlock();

    if (failed || !ready) {
        if (!failed) {
            failure.code = CameraErrorCode::CameraFailed;
            failure.message = "camera did not deliver a frame within 3 seconds";
        }
        if (failure.ok()) {
            failure.code = CameraErrorCode::CameraFailed;
        }
        if (failure.message.empty()) {
            failure.message = "camera failed before delivering a frame";
        }
        impl->markClosed();
        impl->shutdownCamera();
        error = failure;
        return nullptr;
    }

    return std::unique_ptr<CameraSource>(new CameraSource(std::move(impl)));
}

CameraSource::CameraSource(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl))
{
}

CameraSource::~CameraSource()
{
    close();
}

std::optional<RawImage> CameraSource::next()
{
    Impl::State& state = impl_->state;
    std::unique_lock<std::mutex> lock(state.mutex);
    // A camera that silently stops delivering frames would block this
    // call forever; the deadline turns a stall into a camera error the
    // pipeline can report (spec 9). A paused source waits indefinitely
    // by design, so the deadline is only enforced while frames are
    // expected.
    constexpr auto kStallDeadline = std::chrono::seconds(10);
    const auto expectFrame = [&state] {
        return state.closed
               || (!state.paused && state.serial > state.lastReturnedSerial);
    };
    while (!state.changed.wait_for(lock, kStallDeadline, expectFrame)) {
        if (state.closed) {
            return std::nullopt;
        }
        if (state.paused) {
            continue; // paused: keep waiting without a deadline
        }
        state.closed = true;
        state.error.code = CameraErrorCode::CameraFailed;
        state.error.message = "camera delivered no frame for 10 seconds";
        lock.unlock();
        state.changed.notify_all();
        return std::nullopt;
    }
    if (state.closed) {
        return std::nullopt;
    }
    state.lastReturnedSerial = state.serial;
    const int index = state.nextFrameIndex;
    ++state.nextFrameIndex;
    cv::Mat latest = state.latestFrame;
    lock.unlock();

    // The published buffer is never mutated after it is stored, so the
    // deep copy can happen outside the lock.
    RawImage frame;
    frame.image = latest.clone();
    frame.source = impl_->describeText;
    frame.index = index;
    return frame;
}

std::string CameraSource::describe() const
{
    return impl_->describeText;
}

void CameraSource::setPaused(bool paused)
{
    {
        std::lock_guard<std::mutex> lock(impl_->state.mutex);
        impl_->state.paused = paused;
    }
    impl_->state.changed.notify_all();
}

bool CameraSource::isPaused() const noexcept
{
    std::lock_guard<std::mutex> lock(impl_->state.mutex);
    return impl_->state.paused;
}

void CameraSource::close()
{
    impl_->markClosed();
    impl_->shutdownCamera();
}

CameraError CameraSource::lastError() const noexcept
{
    std::lock_guard<std::mutex> lock(impl_->state.mutex);
    return impl_->state.error;
}

const std::string& CameraSource::deviceId() const noexcept
{
    return impl_->deviceId;
}

} // namespace exam_scanner::capture
