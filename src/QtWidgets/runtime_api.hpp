#pragma once

#include <QHash>
#include <QStringList>
#include <QVector>
#include <memory>

namespace jumbo64::ui {

// Runtime-loaded SDL3 gamepad API. No SDL headers or import library are required.
class SdlGamepads final {
public:
    static SdlGamepads& instance();
    ~SdlGamepads();

    [[nodiscard]] bool available() const;
    [[nodiscard]] QString errorString() const;
    [[nodiscard]] QStringList deviceNames();
    [[nodiscard]] QHash<QString, double> levels();
    [[nodiscard]] QString firstActiveInput(double threshold = 0.90);

private:
    SdlGamepads();
    SdlGamepads(const SdlGamepads&) = delete;
    SdlGamepads& operator=(const SdlGamepads&) = delete;
    struct Impl;
    std::unique_ptr<Impl> d_;
};

// SDL3 audio-stream output (runtime-loaded, no SDL SDK required).
class SdlAudioOutput final {
public:
    static SdlAudioOutput& instance();
    ~SdlAudioOutput();
    [[nodiscard]] bool start(int sampleRate = 44100, int channels = 2);
    void stop() noexcept;
    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] QString errorString() const;
    [[nodiscard]] bool submit(const QVector<short>& interleavedPcm);
private:
    SdlAudioOutput();
    SdlAudioOutput(const SdlAudioOutput&) = delete;
    SdlAudioOutput& operator=(const SdlAudioOutput&) = delete;
    struct Impl;
    std::unique_ptr<Impl> d_;
};

// OpenAL Soft output device/context and queued PCM playback.
// Audio samples are supplied by the emulator audio mixer through submit().
class OpenALOutput final {
public:
    static OpenALOutput& instance();
    ~OpenALOutput();

    [[nodiscard]] bool start(int sampleRate = 44100, int channels = 2);
    void stop() noexcept;
    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] QString errorString() const;
    [[nodiscard]] bool submit(const QVector<short>& interleavedPcm);

private:
    OpenALOutput();
    OpenALOutput(const OpenALOutput&) = delete;
    OpenALOutput& operator=(const OpenALOutput&) = delete;
    struct Impl;
    std::unique_ptr<Impl> d_;
};

} // namespace jumbo64::ui
