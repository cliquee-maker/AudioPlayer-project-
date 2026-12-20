#pragma once

// ============================================================================
// КОНТРАКТ (Этап 0) — AudioEngine
// Публичный API движка воспроизведения. GUI кодится строго против этого
// заголовка. Изменения — только по согласованию всей команды!
// Реализация (QMediaPlayer/QAudioOutput) — src/audio/AudioEngine.cpp.
// ============================================================================

#include <QObject>
#include <QString>
#include <QUrl>

#include <filesystem>
#include <vector>

class EqualizerOutput;
class QAudioOutput;
class QMediaDevices;
class QMediaPlayer;
class QTimer;

class AudioEngine : public QObject {
    Q_OBJECT
public:
    enum class PlaybackState { Stopped, Playing, Paused };
    Q_ENUM(PlaybackState)

    explicit AudioEngine(QObject* parent = nullptr);
    ~AudioEngine() override = default;

    // Подготовка файла к воспроизведению; false — файл не открылся.
    // Если в момент вызова что-то играло — новый трек сразу продолжит играть.
    bool open(const std::filesystem::path& file);

    EqualizerOutput& equalizer() const { return *equalizer_; }

    void play();
    void pause();
    void stop();

    void seek(qint64 positionMs);

    void setVolume(float v);  // 0..100
    float volume() const;

    bool isPlaying() const;
    PlaybackState playbackState() const;

    qint64 positionMs() const;
    qint64 durationMs() const;

    // Спектр для визуализатора: 0..1, N полос.
    // Сейчас: пусто/симуляция; позже — FFT. UI не меняется при подмене.
    const std::vector<float>& spectrum() const;

signals:
    void positionChanged(qint64 ms);
    void durationChanged(qint64 ms);
    void stateChanged(bool playing);
    void playbackStateChanged(AudioEngine::PlaybackState state);
    void volumeChanged(float volume);
    void seeked(qint64 positionMs);
    void mediaFinished();
    // Файл не декодируется / нет аудиоустройства — текст ошибки от Qt.
    void errorOccurred(const QString& message);

private:
    void onAudioOutputsChanged();
    void applyDefaultAudioOutput(bool force = false);
    void finishPendingRestore();
    void cancelPendingRestore();

    EqualizerOutput* equalizer_ = nullptr;
    QMediaPlayer* player_ = nullptr;  // декодирование и транспорт (play/pause/seek)
    QAudioOutput* output_ = nullptr;  // звуковое устройство и громкость
    QMediaDevices* mediaDevices_ = nullptr;
    QTimer* outputSyncTimer_ = nullptr;
    float volume_ = 100.0f;           // громкость в шкале UI (0..100)
    std::vector<float> spectrum_;     // пока пустой — FFT подключим позже
    bool userWantsPlaying_ = false;
    bool rebindingOutput_ = false;
    bool hasPendingRestore_ = false;
    qint64 pendingRestorePositionMs_ = -1;
    PlaybackState pendingResumeState_ = PlaybackState::Stopped;
    QUrl savedRebindSource_;
    qint64 savedRebindPosMs_ = -1;
    PlaybackState savedRebindState_ = PlaybackState::Stopped;
    bool hasSavedRebind_ = false;
};
