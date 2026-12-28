#pragma once

// Private to the capture module: the QObject worker that owns the Qt
// Multimedia camera objects on the camera thread. Not installed as a
// public header; no Qt type crosses camera_source.hpp.

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <QtMultimedia/QCamera>
#include <QtMultimedia/QCameraDevice>
#include <QtMultimedia/QMediaCaptureSession>
#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoSink>

#include <QImage>
#include <QObject>
#include <QString>

#include <cstddef>
#include <functional>
#include <utility>

namespace exam_scanner::capture {

/// Worker object living in the camera thread (moved there before the
/// thread starts). QCamera, QMediaCaptureSession and QVideoSink are
/// created in start() on that thread and destroyed with the worker, so
/// camera backend code never runs on the caller's thread.
///
/// Callbacks are invoked on the worker's thread only: `onFrame` receives
/// a freshly owned 8-bit BGR image for every decoded frame, `onError`
/// receives an English diagnostic when the camera reports a failure.
class CameraWorker : public QObject {
    Q_OBJECT

public:
    using FrameCallback = std::function<void(cv::Mat)>;
    using ErrorCallback = std::function<void(const QString&)>;

    CameraWorker(const QCameraDevice& device,
                 FrameCallback onFrame,
                 ErrorCallback onError,
                 QObject* parent = nullptr)
        : QObject(parent)
        , device_(device)
        , onFrame_(std::move(onFrame))
        , onError_(std::move(onError))
    {
    }

    ~CameraWorker() override { stop(); }

    /// Creates the capture objects and activates the camera. Must be
    /// invoked on the worker's thread (queued invocation).
    void start()
    {
        if (started_) {
            return;
        }
        started_ = true;

        camera_ = new QCamera(device_, this);
        session_ = new QMediaCaptureSession(this);
        sink_ = new QVideoSink(this);
        session_->setCamera(camera_);
        session_->setVideoSink(sink_);

        connect(sink_, &QVideoSink::videoFrameChanged, this, &CameraWorker::handleFrame);
        connect(camera_, &QCamera::errorOccurred, this, &CameraWorker::handleCameraError);

        camera_->start();
    }

    /// Stops the camera; idempotent and safe if the camera emits an error
    /// while stopping. The capture objects are children of the worker and
    /// are destroyed with it on the worker's thread.
    void stop()
    {
        QCamera* const camera = camera_;
        camera_ = nullptr;
        if (camera != nullptr) {
            camera->stop();
        }
    }

private:
    void handleFrame(const QVideoFrame& frame)
    {
        if (!frame.isValid()) {
            return;
        }
        QImage image = frame.toImage();
        if (image.isNull()) {
            return;
        }
        if (image.format() != QImage::Format_ARGB32) {
            image = image.convertToFormat(QImage::Format_ARGB32);
            if (image.isNull()) {
                return;
            }
        }
        if (image.width() <= 0 || image.height() <= 0) {
            return;
        }
        // bits() detaches any shared pixel data, so the buffer is ours
        // while it is converted (the frame may recycle its own storage).
        uchar* const bits = image.bits();
        if (bits == nullptr) {
            return;
        }
        const cv::Mat argb(image.height(), image.width(), CV_8UC4, bits,
                           static_cast<std::size_t>(image.bytesPerLine()));
        const cv::Mat owned = argb.clone();
        cv::Mat bgr;
        cv::cvtColor(owned, bgr, cv::COLOR_BGRA2BGR);
        if (!bgr.empty() && onFrame_) {
            onFrame_(std::move(bgr));
        }
    }

    void handleCameraError(QCamera::Error error, const QString& errorString)
    {
        if (error == QCamera::NoError) {
            return;
        }
        stop();
        if (onError_) {
            const QString message = errorString.isEmpty()
                ? QStringLiteral("the camera reported an error")
                : errorString;
            onError_(message);
        }
    }

    QCameraDevice device_;
    FrameCallback onFrame_;
    ErrorCallback onError_;
    QCamera* camera_ = nullptr;
    QMediaCaptureSession* session_ = nullptr;
    QVideoSink* sink_ = nullptr;
    bool started_ = false;
};

} // namespace exam_scanner::capture
