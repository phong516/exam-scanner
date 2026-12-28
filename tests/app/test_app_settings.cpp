// Tests for the application preferences (app/app_settings.hpp, M7b).
//
// Each test works on a unique, not-yet-existing INI file inside the
// system temp directory (no QCoreApplication is needed: AppSettings opens
// QSettings with an explicit file path and QSettings::IniFormat).

#include <app_settings.hpp>

#include "TestMacros.hpp"

#include <QCoreApplication>
#include <QString>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>

namespace {

using exam_scanner::app::AppSettings;

const QString kDeviceId = QStringLiteral("camera-0");
const QString kModelsDir = QStringLiteral("C:/models/vietocr-onnx");
const QString kConfigPath = QStringLiteral("C:/configs/demo-12q-101.json");

QString toQString(const std::filesystem::path& path)
{
#if defined(_WIN32)
    return QString::fromStdWString(path.wstring());
#else
    return QString::fromStdString(path.string()); // UTF-8 native on Linux
#endif
}

/// A unique INI path inside the system temp directory, removed on
/// destruction; the file itself does not exist when constructed.
class TempIniFile {
public:
    TempIniFile()
    {
        static int counter = 0;
        ++counter;
        path_ = std::filesystem::temp_directory_path()
            / ("exam_scanner_app_settings_test_"
               + std::to_string(QCoreApplication::applicationPid()) + "_"
               + std::to_string(counter) + ".ini");
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
    }

    ~TempIniFile()
    {
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
    }

    TempIniFile(const TempIniFile&) = delete;
    TempIniFile& operator=(const TempIniFile&) = delete;

    const std::filesystem::path& path() const { return path_; }
    QString qStringPath() const { return toQString(path_); }

private:
    std::filesystem::path path_;
};

std::string readText(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream content;
    content << in.rdbuf();
    return content.str();
}

bool contains(const std::string& text, const std::string& needle)
{
    return text.find(needle) != std::string::npos;
}

} // namespace

EXAM_TEST_CASE(freshFileGivesEmptyDefaults)
{
    TempIniFile file;
    AppSettings settings(file.qStringPath());

    EXPECT_TRUE(settings.cameraDeviceId().isEmpty());
    EXPECT_TRUE(settings.ocrModelsDirectory().isEmpty());
    EXPECT_TRUE(settings.lastExamConfigPath().isEmpty());
}

EXAM_TEST_CASE(valuesRoundTripAcrossInstances)
{
    TempIniFile file;
    {
        AppSettings settings(file.qStringPath());
        settings.setCameraDeviceId(kDeviceId);
        settings.setOcrModelsDirectory(kModelsDir);
        settings.setLastExamConfigPath(kConfigPath);

        EXPECT_EQ(settings.cameraDeviceId(), kDeviceId);
        EXPECT_EQ(settings.ocrModelsDirectory(), kModelsDir);
        EXPECT_EQ(settings.lastExamConfigPath(), kConfigPath);
    }

    // A second instance over the same file reads back what was written.
    AppSettings reopened(file.qStringPath());
    EXPECT_EQ(reopened.cameraDeviceId(), kDeviceId);
    EXPECT_EQ(reopened.ocrModelsDirectory(), kModelsDir);
    EXPECT_EQ(reopened.lastExamConfigPath(), kConfigPath);
}

EXAM_TEST_CASE(fileIsIniFormat)
{
    TempIniFile file;
    {
        AppSettings settings(file.qStringPath());
        settings.setCameraDeviceId(kDeviceId);
        settings.setOcrModelsDirectory(kModelsDir);
        settings.setLastExamConfigPath(kConfigPath);
    }

    EXPECT_TRUE(std::filesystem::exists(file.path()));

    // QSettings writes INI sections ("[camera]"), never the registry.
    const std::string text = readText(file.path());
    EXPECT_TRUE(contains(text, "[camera]"));
    EXPECT_TRUE(contains(text, "deviceId=" + kDeviceId.toStdString()));
    EXPECT_TRUE(contains(text, "[ocr]"));
    EXPECT_TRUE(contains(text, "modelsDirectory=" + kModelsDir.toStdString()));
    EXPECT_TRUE(contains(text, "[exam]"));
    EXPECT_TRUE(contains(text, "configPath=" + kConfigPath.toStdString()));
}

EXAM_TEST_CASE(removedFileRestoresEmptyDefaults)
{
    TempIniFile file;
    {
        AppSettings settings(file.qStringPath());
        settings.setCameraDeviceId(kDeviceId);
        settings.setOcrModelsDirectory(kModelsDir);
        settings.setLastExamConfigPath(kConfigPath);
    }

    std::error_code ignored;
    std::filesystem::remove(file.path(), ignored);
    EXPECT_TRUE(!std::filesystem::exists(file.path()));

    // A missing file is not an error: the station starts with defaults.
    AppSettings reopened(file.qStringPath());
    EXPECT_TRUE(reopened.cameraDeviceId().isEmpty());
    EXPECT_TRUE(reopened.ocrModelsDirectory().isEmpty());
    EXPECT_TRUE(reopened.lastExamConfigPath().isEmpty());
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
