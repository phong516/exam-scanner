// Exam Scanner - application entry point.
//
// Foundation milestone: this executable only proves that the build works
// and that the core library is linked. The real bootstrap (QApplication,
// main window, module wiring) arrives with the UI milestone; see
// docs/ARCHITECTURE.md for the roadmap.

#include <exam_scanner/core/version.hpp>

#include <cstdio>

int main()
{
    std::printf("Exam Scanner %s\n", exam_scanner::core::versionString().c_str());
    return 0;
}
