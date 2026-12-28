#include "app_settings.hpp"

#include <QSettings>
#include <QString>

#include <memory>

namespace exam_scanner::app {

// Preference keys (docs/ARCHITECTURE.md 4.7). Three keys only: a database
// and any result history are ruled out by the spec (sections 2 and 16).
//
//   camera/deviceId       the operator's last selected camera; written to
//                         the [camera] INI section. Reconnected at startup
//                         when still enumerated (fixed-camera station).
//   ocr/modelsDirectory   the VietOCR model directory, so OCR identity
//                         survives restarts without the --models option.
//   exam/configPath       the last successfully loaded exam configuration
//                         file, auto-loaded on the next launch.

AppSettings::AppSettings(const QString& iniFilePath)
    : settings_(std::make_unique<QSettings>(iniFilePath, QSettings::IniFormat))
{
}

AppSettings::~AppSettings() = default;

QString AppSettings::cameraDeviceId() const
{
    return settings_->value(QStringLiteral("camera/deviceId")).toString();
}

void AppSettings::setCameraDeviceId(const QString& deviceId)
{
    settings_->setValue(QStringLiteral("camera/deviceId"), deviceId);
    // Crash-safe for a scanning station: flush to disk immediately.
    settings_->sync();
}

QString AppSettings::ocrModelsDirectory() const
{
    return settings_->value(QStringLiteral("ocr/modelsDirectory")).toString();
}

void AppSettings::setOcrModelsDirectory(const QString& directory)
{
    settings_->setValue(QStringLiteral("ocr/modelsDirectory"), directory);
    settings_->sync();
}

QString AppSettings::lastExamConfigPath() const
{
    return settings_->value(QStringLiteral("exam/configPath")).toString();
}

void AppSettings::setLastExamConfigPath(const QString& filePath)
{
    settings_->setValue(QStringLiteral("exam/configPath"), filePath);
    settings_->sync();
}

} // namespace exam_scanner::app
