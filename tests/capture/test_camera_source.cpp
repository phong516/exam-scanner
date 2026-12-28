// Tests for CameraSource and listCameras (M5c): device enumeration and the
// open-time error paths. No test requires a physical camera, so the suite
// runs the same on machines with and without video hardware; live frame
// delivery is covered by the manual checklist in docs/TESTING.md.

#include <exam_scanner/capture/camera_source.hpp>

#include "TestMacros.hpp"

#include <QCoreApplication>

#include <memory>
#include <set>
#include <string>
#include <vector>

using exam_scanner::capture::CameraDevice;
using exam_scanner::capture::CameraError;
using exam_scanner::capture::CameraErrorCode;
using exam_scanner::capture::CameraSource;
using exam_scanner::capture::listCameras;

EXAM_TEST_CASE(deviceListingSucceedsWithoutACamera)
{
    const std::vector<CameraDevice> first = listCameras();

    // Callable on any machine: the list may be empty, but device ids that
    // are present must be unique.
    std::set<std::string> uniqueIds;
    int nonEmptyIds = 0;
    for (const CameraDevice& device : first) {
        if (!device.id.empty()) {
            ++nonEmptyIds;
            EXPECT_TRUE(uniqueIds.insert(device.id).second);
        }
    }
    EXPECT_EQ(static_cast<int>(uniqueIds.size()), nonEmptyIds);

    // Enumeration is repeatable within the same process.
    const std::vector<CameraDevice> second = listCameras();
    EXPECT_EQ(second.size(), first.size());
}

EXAM_TEST_CASE(unknownDeviceIsAnOpenError)
{
    CameraError error;
    std::unique_ptr<CameraSource> source =
        CameraSource::open("exam-scanner-nonexistent-device", error);

    EXPECT_TRUE(source == nullptr);
    EXPECT_TRUE(error.code == CameraErrorCode::DeviceNotFound);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(emptyDeviceListIsAnOpenError)
{
    if (!listCameras().empty()) {
        // A camera is attached, so open("") would open the default device
        // instead of failing here; the unknown-id case covers
        // DeviceNotFound on every machine.
        return;
    }

    CameraError error;
    std::unique_ptr<CameraSource> source = CameraSource::open("", error);

    EXPECT_TRUE(source == nullptr);
    EXPECT_TRUE(error.code == CameraErrorCode::DeviceNotFound);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    return ::exam_scanner::test::runAllTests();
}
