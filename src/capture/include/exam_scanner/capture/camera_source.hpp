#pragma once

#include <exam_scanner/capture/sheet_image_source.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace exam_scanner::capture {

/// A video-input device reported by the operating system.
struct CameraDevice {
    /// Opaque system identifier; pass it to CameraSource::open() to select
    /// this device again.
    std::string id;
    /// Human-readable device name, e.g. "Logitech C920".
    std::string description;
};

/// Lists the available video-input devices, in the order reported by the
/// system. Returns an empty vector when no camera is attached. A
/// QCoreApplication (any flavor) must exist. Plain strings on purpose:
/// no Qt type crosses this header.
std::vector<CameraDevice> listCameras();

/// Machine-readable reason why a camera could not be opened, or why a
/// running camera stopped delivering frames.
enum class CameraErrorCode {
    None,
    /// The requested device id is not attached, or no camera is available
    /// when the default device was requested.
    DeviceNotFound,
    /// The camera exists but could not be started or reported a failure
    /// (permission denied, busy device, driver error, no frame in time).
    CameraFailed,
};

/// Expected failure returned by CameraSource::open(), and the error that
/// exhausted a running camera (see CameraSource::lastError()). Carried by
/// value; never thrown (see docs/ARCHITECTURE.md section 5).
struct CameraError {
    CameraErrorCode code = CameraErrorCode::None;
    /// English diagnostic for logs and tests. User-facing Vietnamese
    /// messages are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == CameraErrorCode::None; }
};

/// Live capture from one camera (docs/ARCHITECTURE.md section 4.5, M5c).
///
/// Wraps Qt Multimedia's QCamera/QMediaCaptureSession/QVideoSink behind
/// the backend-independent ISheetImageSource interface. The camera and
/// its capture objects live on a dedicated worker thread with its own
/// event loop, so the caller's thread never runs camera backend code:
/// it only waits where documented (open() waits for the first frame,
/// next() waits for a frame, close() releases the device).
///
/// Only the latest frame is kept: frames that arrive while the consumer
/// is busy replace the stored one instead of queueing (PROJECT_SPEC.md
/// section 14). Frames are delivered as 8-bit BGR images.
///
/// This header is Qt-free; all Qt types stay behind the pimpl.
class CameraSource final : public ISheetImageSource {
public:
    /// Opens the camera with `deviceId` from listCameras(). An empty
    /// `deviceId` opens the system default video input. A QCoreApplication
    /// must exist. On failure `error` describes the problem (DeviceNotFound
    /// or CameraFailed) and the returned pointer is null; open() never
    /// throws. The caller owns the source.
    ///
    /// open() returns once the camera has delivered its first frame, so a
    /// returned source is known to be streaming (this may take up to a few
    /// seconds on slow devices).
    static std::unique_ptr<CameraSource> open(const std::string& deviceId,
                                              CameraError& error);

    /// Closes the camera (see close()). Never throws.
    ~CameraSource() override;

    /// Blocks until a frame newer than the last returned one is
    /// available, then returns it; only the latest frame is kept, so
    /// outdated frames are dropped. While the source is paused no frame
    /// is delivered and the call keeps waiting (indefinitely, by
    /// design). A camera that stops delivering frames without
    /// reporting an error (driver stall, suspended device) exhausts
    /// the source with a CameraFailed stall error after 10 seconds, so
    /// the pipeline can surface it and the operator can reconnect
    /// (PROJECT_SPEC.md section 9) instead of blocking forever.
    /// Returns sticky std::nullopt once the source is closed, the
    /// camera errored (see lastError()) or the source is being
    /// destroyed. May be called from any thread.
    std::optional<RawImage> next() override;

    /// "camera: <device description>", e.g. "camera: Logitech C920".
    std::string describe() const override;

    /// Pauses or resumes frame delivery. While paused, next() keeps
    /// waiting; the camera stays open and no error is recorded (a user
    /// pause is not a camera failure, PROJECT_SPEC.md section 9). May be
    /// called from any thread.
    void setPaused(bool paused);
    bool isPaused() const noexcept;

    /// Closes the camera, stops the camera thread and wakes every blocked
    /// next() (they return std::nullopt, stickily). Idempotent; does not
    /// record an error. Call it from the thread that owns the source.
    /// Implicitly called by the destructor.
    void close();

    /// The error that exhausted the source, if any: CameraFailed with the
    /// camera's diagnostic when the device failed, None when the source
    /// was closed by the user or is still running. Complete once next()
    /// has returned std::nullopt. Returned by value: the camera thread may
    /// record the error concurrently.
    CameraError lastError() const noexcept;

    /// The identifier of the opened device. When open() was given an empty
    /// id, this is the resolved id of the default device, so the UI can
    /// reopen the same camera after an error.
    const std::string& deviceId() const noexcept;

private:
    struct Impl;

    explicit CameraSource(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

} // namespace exam_scanner::capture
