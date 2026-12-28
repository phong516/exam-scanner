#pragma once

#include <QString>

#include <memory>

class QSettings;

namespace exam_scanner::app {

/// Application preferences (M7b, ARCHITECTURE 4.7): INI-backed QSettings,
/// registry free. The file lives next to the executable so a portable
/// install carries its own settings. No database: the spec forbids one.
///
/// Exactly three preferences are stored (see app_settings.cpp for the
/// key names): the remembered camera device, the VietOCR model
/// directory and the last successfully loaded exam-config path.
class AppSettings {
public:
    /// Opens (or creates) the INI file at `iniFilePath`.
    explicit AppSettings(const QString& iniFilePath);
    /// Out of line: QSettings is only forward-declared in this header.
    ~AppSettings();

    /// Remembered camera device id; empty when never selected.
    QString cameraDeviceId() const;
    void setCameraDeviceId(const QString& deviceId);
    /// VietOCR model directory; empty when OCR identity is unavailable.
    QString ocrModelsDirectory() const;
    void setOcrModelsDirectory(const QString& directory);
    /// Last successfully loaded exam-config path; empty when none.
    QString lastExamConfigPath() const;
    void setLastExamConfigPath(const QString& filePath);

private:
    std::unique_ptr<QSettings> settings_;
};

} // namespace exam_scanner::app
