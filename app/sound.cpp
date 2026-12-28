#include "sound.hpp"

#include <QByteArray>
#include <QFile>
#include <QSoundEffect>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

#include <cmath>
#include <cstring>

namespace exam_scanner::app {
namespace {

constexpr double kPi = 3.14159265358979323846;

/// A 150 ms 1318 Hz sine burst with a short fade: a small, pleasant
/// "ting" that needs no audio asset on disk.
QByteArray makeTingWav()
{
    constexpr int sampleRate = 8000;
    constexpr int sampleCount = sampleRate / 8 * 3 / 2; // 150 ms
    constexpr double frequency = 1318.51; // E6
    constexpr double amplitude = 0.45;
    constexpr int fadeSamples = sampleRate / 200; // 5 ms

    QByteArray samples(sampleCount * 2, Qt::Uninitialized);
    for (int i = 0; i < sampleCount; ++i) {
        double envelope = 1.0;
        if (i < fadeSamples) {
            envelope = static_cast<double>(i) / fadeSamples;
        } else if (i > sampleCount - fadeSamples) {
            envelope = static_cast<double>(sampleCount - i) / fadeSamples;
        }
        const double value =
            amplitude * envelope * std::sin(2.0 * kPi * frequency * i / sampleRate);
        const auto pcm = static_cast<short>(value * 32767.0);
        std::memcpy(samples.data() + i * 2, &pcm, 2);
    }

    QByteArray header;
    const auto append32 = [&header](quint32 value) {
        char bytes[4];
        std::memcpy(bytes, &value, 4);
        header.append(bytes, 4);
    };
    const auto append16 = [&header](quint16 value) {
        char bytes[2];
        std::memcpy(bytes, &value, 2);
        header.append(bytes, 2);
    };

    header.append("RIFF");
    append32(36 + static_cast<quint32>(samples.size()));
    header.append("WAVE");
    header.append("fmt ");
    append32(16);                            // PCM chunk size
    append16(1);                             // PCM format
    append16(1);                             // mono
    append32(sampleRate);
    append32(sampleRate * 2);                // byte rate
    append16(2);                             // block align
    append16(16);                            // bits per sample
    header.append("data");
    append32(static_cast<quint32>(samples.size()));

    return header + samples;
}

} // namespace

CompletionSounds::CompletionSounds(QObject* parent)
    : QObject(parent)
{
    tempDir_ = new QTemporaryDir();
    const QString path = tempDir_->filePath(QStringLiteral("ting.wav"));
    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(makeTingWav());
        file.close();
    }

    const QUrl url = QUrl::fromLocalFile(path);
    first_ = new QSoundEffect(this);
    first_->setSource(url);
    first_->setVolume(0.6f);
    second_ = new QSoundEffect(this);
    second_->setSource(url);
    second_->setVolume(0.6f);
}

CompletionSounds::~CompletionSounds()
{
    // Not a QObject: owned directly. Removing it also removes the
    // generated WAV (QTemporaryDir cleans up on destruction).
    delete tempDir_;
}

void CompletionSounds::playStudentCompleted()
{
    if (first_ == nullptr || second_ == nullptr) {
        return;
    }
    first_->play();
    QTimer::singleShot(300, this, [this] { second_->play(); });
}

} // namespace exam_scanner::app
