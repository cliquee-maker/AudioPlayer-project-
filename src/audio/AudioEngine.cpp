#include "audio/AudioEngine.hpp"
#include "audio/EqualizerOutput.hpp"

#include <QAudio>
#include <QAudioDevice>
#include <QAudioOutput>
#include <QFileInfo>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QTimer>
#include <QUrl>
#include <QtNumeric>

#include <algorithm>

namespace {

constexpr int kOutputSyncDebounceMs = 200;

QAudioDevice preferredAudioOutput() {
    QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (!device.isNull()) return device;
    const QList<QAudioDevice> outputs = QMediaDevices::audioOutputs();
    return outputs.isEmpty() ? QAudioDevice() : outputs.first();
}

bool deviceStillAvailable(const QAudioDevice& device) {
    if (device.isNull()) return false;
    const QByteArray id = device.id();
    for (const QAudioDevice& candidate : QMediaDevices::audioOutputs()) {
        if (candidate.id() == id) return true;
    }
    return false;
}

float toLinearVolume(float uiVolume) {
    // Ухо воспринимает громкость логарифмически: без перевода шкалы
    // вся регулировка сосредоточилась бы в начале ползунка
    return QAudio::convertVolume(uiVolume / 100.0f,
                                 QAudio::LogarithmicVolumeScale,
                                 QAudio::LinearVolumeScale);
}

}  // namespace

AudioEngine::AudioEngine(QObject* parent) : QObject(parent) {
    // Плеер, трекер устройств и аудиовыход — дочерние объекты движка, Qt удалит их сам
    player_ = new QMediaPlayer(this);
    mediaDevices_ = new QMediaDevices(this);
    outputSyncTimer_ = new QTimer(this);
    outputSyncTimer_->setSingleShot(true);
    outputSyncTimer_->setInterval(kOutputSyncDebounceMs);

    const QAudioDevice initial = preferredAudioOutput();
    output_ = initial.isNull() ? new QAudioOutput(this)
                               : new QAudioOutput(initial, this);
    player_->setAudioOutput(output_);
    output_->setVolume(toLinearVolume(volume_));

    equalizer_ = new EqualizerOutput(player_);

    connect(outputSyncTimer_, &QTimer::timeout, this,
            [this] { applyDefaultAudioOutput(false); });
    connect(mediaDevices_, &QMediaDevices::audioOutputsChanged, this,
            &AudioEngine::onAudioOutputsChanged);

    // Позиция и длительность: сигналы плеера пробрасываем как есть
    connect(player_, &QMediaPlayer::positionChanged, this,
            [this](qint64 ms) {
                if (!rebindingOutput_) emit positionChanged(ms);
            });
    connect(player_, &QMediaPlayer::durationChanged, this,
            &AudioEngine::durationChanged);

    // Состояние плеера (играет/пауза/стоп) -> простой флаг «играет»
    connect(player_, &QMediaPlayer::playbackStateChanged, this,
            [this](QMediaPlayer::PlaybackState state) {
                if (rebindingOutput_) return;
                emit stateChanged(state == QMediaPlayer::PlayingState);
                emit playbackStateChanged(playbackState());
            });

    // Трек доиграл до конца -> GUI решает, что включать дальше
    connect(player_, &QMediaPlayer::mediaStatusChanged, this,
            [this](QMediaPlayer::MediaStatus status) {
                if (status == QMediaPlayer::LoadedMedia ||
                    status == QMediaPlayer::BufferedMedia) {
                    finishPendingRestore();
                } else if (status == QMediaPlayer::EndOfMedia) {
                    if (!rebindingOutput_) {
                        userWantsPlaying_ = false;
                        emit mediaFinished();
                    }
                } else if (status == QMediaPlayer::InvalidMedia) {
                    if (rebindingOutput_) cancelPendingRestore();
                }
            });

    // Ошибки декодирования/устройства отдаём наружу текстом
    connect(player_, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error error, const QString& message) {
                if (rebindingOutput_) cancelPendingRestore();
                if (error != QMediaPlayer::NoError) emit errorOccurred(message);
            });
}

bool AudioEngine::open(const std::filesystem::path& file) {
    hasPendingRestore_ = false;
    pendingRestorePositionMs_ = -1;
    pendingResumeState_ = PlaybackState::Stopped;
    hasSavedRebind_ = false;
    savedRebindSource_.clear();
    savedRebindPosMs_ = -1;
    savedRebindState_ = PlaybackState::Stopped;
    rebindingOutput_ = false;

    // Проверяем файл сразу: QMediaPlayer грузит асинхронно и про
    // несуществующий путь сообщил бы только сигналом ошибки
    const QFileInfo info(file);
    if (!info.isFile() || !info.isReadable()) {
        // Иначе следующий безусловный play() запустил бы прежний трек.
        userWantsPlaying_ = false;
        player_->setSource(QUrl());
        return false;
    }

    if (output_ == nullptr || outputSyncTimer_->isActive()) {
        applyDefaultAudioOutput(false);
    }

    const QUrl source = QUrl::fromLocalFile(info.absoluteFilePath());
    // Сдвиг текущего индекса при move()/removeAt() не должен перематывать
    // тот же самый файл.
    if (player_->source() == source) return true;

    // setSource останавливает плеер — если играли, продолжаем уже новый трек
    const bool resume = isPlaying() || userWantsPlaying_;
    player_->setSource(source);
    if (resume) player_->play();
    return true;
}

void AudioEngine::play() {
    userWantsPlaying_ = true;
    if (outputSyncTimer_->isActive() || output_ == nullptr) {
        if (hasSavedRebind_) savedRebindState_ = PlaybackState::Playing;
        applyDefaultAudioOutput(false);
    }
    if (hasPendingRestore_) {
        pendingResumeState_ = PlaybackState::Playing;
        return;
    }
    player_->play();
}

void AudioEngine::onAudioOutputsChanged() {
    if (output_ != nullptr && !output_->device().isNull() &&
        !deviceStillAvailable(output_->device())) {
        if (!hasSavedRebind_) {
            savedRebindSource_ = player_->source();
            savedRebindPosMs_ = std::max<qint64>(0, positionMs());
            savedRebindState_ = (userWantsPlaying_ || isPlaying())
                ? PlaybackState::Playing
                : playbackState();
            hasSavedRebind_ = true;
        }
        rebindingOutput_ = true;
        player_->stop();
        player_->setAudioOutput(nullptr);
        delete output_;
        output_ = nullptr;
    }
    outputSyncTimer_->start();
}

void AudioEngine::applyDefaultAudioOutput(bool force) {
    if (outputSyncTimer_->isActive()) outputSyncTimer_->stop();

    const QAudioDevice target = preferredAudioOutput();
    if (target.isNull()) {
        if (!hasSavedRebind_) rebindingOutput_ = false;
        return;
    }

    if (!force && output_ != nullptr && output_->device().id() == target.id() &&
        deviceStillAvailable(output_->device())) {
        hasSavedRebind_ = false;
        rebindingOutput_ = false;
        return;
    }

    const QUrl source = hasSavedRebind_ ? savedRebindSource_ : player_->source();
    const qint64 pos = hasSavedRebind_
        ? savedRebindPosMs_
        : std::max<qint64>(0, positionMs());
    const PlaybackState targetState = hasSavedRebind_
        ? savedRebindState_
        : ((userWantsPlaying_ || isPlaying()) ? PlaybackState::Playing
                                              : playbackState());
    hasSavedRebind_ = false;
    savedRebindSource_.clear();
    savedRebindPosMs_ = -1;
    savedRebindState_ = PlaybackState::Stopped;

    rebindingOutput_ = true;
    player_->stop();
    player_->setAudioOutput(nullptr);
    if (output_ != nullptr) {
        delete output_;
        output_ = nullptr;
    }

    output_ = new QAudioOutput(target, this);
    output_->setVolume(toLinearVolume(volume_));
    player_->setAudioOutput(output_);

    if (!source.isEmpty()) {
        hasPendingRestore_ = true;
        pendingRestorePositionMs_ = pos;
        pendingResumeState_ = targetState;
        player_->setSource(QUrl());
        player_->setSource(source);
        if (player_->mediaStatus() == QMediaPlayer::LoadedMedia ||
            player_->mediaStatus() == QMediaPlayer::BufferedMedia) {
            finishPendingRestore();
        }
    } else {
        rebindingOutput_ = false;
        emit stateChanged(isPlaying());
        emit playbackStateChanged(playbackState());
    }
}

void AudioEngine::finishPendingRestore() {
    if (!hasPendingRestore_) return;
    const qint64 pos = pendingRestorePositionMs_;
    const PlaybackState targetState = pendingResumeState_;
    hasPendingRestore_ = false;
    pendingRestorePositionMs_ = -1;
    pendingResumeState_ = PlaybackState::Stopped;

    if (pos > 0) {
        const qint64 dur = player_->duration();
        const qint64 clamped = dur > 0 ? std::clamp<qint64>(pos, 0, dur) : pos;
        player_->setPosition(clamped);
    }

    if (targetState == PlaybackState::Playing) {
        player_->play();
    } else if (targetState == PlaybackState::Paused) {
        player_->pause();
    }

    rebindingOutput_ = false;
    emit stateChanged(isPlaying());
    emit playbackStateChanged(playbackState());
}

void AudioEngine::cancelPendingRestore() {
    hasPendingRestore_ = false;
    pendingRestorePositionMs_ = -1;
    pendingResumeState_ = PlaybackState::Stopped;
    hasSavedRebind_ = false;
    savedRebindSource_.clear();
    savedRebindPosMs_ = -1;
    savedRebindState_ = PlaybackState::Stopped;
    rebindingOutput_ = false;
    emit stateChanged(isPlaying());
    emit playbackStateChanged(playbackState());
}

void AudioEngine::pause() {
    userWantsPlaying_ = false;
    if (hasSavedRebind_) savedRebindState_ = PlaybackState::Paused;
    if (hasPendingRestore_) {
        pendingResumeState_ = PlaybackState::Paused;
        return;
    }
    player_->pause();
}

void AudioEngine::stop() {
    userWantsPlaying_ = false;
    cancelPendingRestore();
    player_->stop();
}

void AudioEngine::seek(qint64 positionMs) {
    if (hasPendingRestore_) {
        pendingRestorePositionMs_ = std::max<qint64>(0, positionMs);
        emit seeked(pendingRestorePositionMs_);
        return;
    }
    // Не даём уйти за границы трека
    const qint64 maxMs = std::max<qint64>(0, player_->duration());
    const qint64 target = std::clamp<qint64>(positionMs, 0, maxMs);
    equalizer_->flush();
    player_->setPosition(target);
    emit seeked(target);
}

void AudioEngine::setVolume(float v) {
    const float clamped = std::clamp(v, 0.0f, 100.0f);
    const bool changed = !qFuzzyCompare(volume_ + 1.0f, clamped + 1.0f);
    volume_ = clamped;
    if (output_ != nullptr) output_->setVolume(toLinearVolume(volume_));
    if (changed) emit volumeChanged(volume_);
}

float AudioEngine::volume() const {
    return volume_;
}

bool AudioEngine::isPlaying() const {
    return player_->playbackState() == QMediaPlayer::PlayingState;
}

AudioEngine::PlaybackState AudioEngine::playbackState() const {
    switch (player_->playbackState()) {
    case QMediaPlayer::PlayingState:
        return PlaybackState::Playing;
    case QMediaPlayer::PausedState:
        return PlaybackState::Paused;
    case QMediaPlayer::StoppedState:
    default:
        return PlaybackState::Stopped;
    }
}

qint64 AudioEngine::positionMs() const {
    if (hasPendingRestore_ && pendingRestorePositionMs_ >= 0) {
        return pendingRestorePositionMs_;
    }
    if (hasSavedRebind_ && savedRebindPosMs_ >= 0) {
        return savedRebindPosMs_;
    }
    return player_->position();
}

qint64 AudioEngine::durationMs() const {
    return player_->duration();
}

const std::vector<float>& AudioEngine::spectrum() const {
    return spectrum_;
}
