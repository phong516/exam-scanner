#pragma once

#include <QObject>

class QSoundEffect;
class QTemporaryDir;

namespace exam_scanner::app {

/// Plays the confirmation sounds of PROJECT_SPEC.md §4.3.
///
/// The "ting" WAV is generated at runtime (a short sine burst with a
/// fade) and written to a temporary directory once, so the application
/// ships without audio assets and stays fully offline. Lives on the UI
/// thread; sounds are triggered by ScanController when a student is
/// finalized.
///
/// Single-page sheets complete the page and the student at the same
/// moment, so the two "ting"s of student finalization are played and
/// the single page sound is not layered on top.
class CompletionSounds : public QObject {
    Q_OBJECT

public:
    explicit CompletionSounds(QObject* parent = nullptr);
    ~CompletionSounds() override;

    /// Two short confirmation sounds: all expected questions of a
    /// student were collected and classified (spec §4.3). Never played
    /// for duplicate or ignored pages.
    void playStudentCompleted();

private:
    QSoundEffect* first_ = nullptr;
    QSoundEffect* second_ = nullptr;
    QTemporaryDir* tempDir_ = nullptr;
};

} // namespace exam_scanner::app
