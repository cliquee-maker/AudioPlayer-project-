#include "stats/PlaybackTracker.hpp"

#include "stats/ListeningStats.hpp"

#include <QDateTime>

#include <algorithm>

namespace {

// Позиция QMediaPlayer приходит примерно раз в секунду. Скачок больше этого
// значения считаем перемоткой и не добавляем к прослушанному времени.
constexpr qint64 kMaxPositionDeltaMs = 2000;

}  // namespace

PlaybackTracker::PlaybackTracker(ListeningStats& stats, QObject* parent)
    : QObject(parent), stats_(stats) {}

PlaybackTracker::~PlaybackTracker() {
    flush();
}

void PlaybackTracker::setCurrentTrack(const Track& track) {
    if (track.path.empty()) {
        flush();
        hasTrack_ = false;
        playing_ = false;
        currentTrack_ = Track{};
        resetSession();
        return;
    }

    // Повторный вызов для того же трека не должен обрывать текущую сессию.
    if (hasTrack_ && currentTrack_.path == track.path) {
        currentTrack_ = track;
        return;
    }

    flush();
    currentTrack_ = track;
    hasTrack_ = true;
    resetSession();
}

void PlaybackTracker::onPositionChanged(qint64 posMs) {
    if (!hasTrack_) return;

    // На паузе позиция не двигается; если пользователь перемотал на паузе,
    // новая позиция станет опорной при возобновлении.
    if (!playing_) {
        lastPositionMs_ = posMs;
        return;
    }

    if (lastPositionMs_ < 0) {
        lastPositionMs_ = posMs;
        return;
    }

    const qint64 delta = posMs - lastPositionMs_;
    if (delta > 0 && delta <= kMaxPositionDeltaMs) {
        listenedMs_ += delta;
        persistSession();
    }
    lastPositionMs_ = posMs;
}

void PlaybackTracker::onStateChanged(bool playing) {
    playing_ = playing;
    if (playing) {
        beginSessionIfNeeded();
    } else {
        // Следующий positionChanged задаст новую опорную точку.
        lastPositionMs_ = -1;
    }
}

void PlaybackTracker::onMediaFinished() {
    if (!hasTrack_) return;

    if (currentTrack_.durationMs > 0) {
        listenedMs_ = std::max(listenedMs_, currentTrack_.durationMs);
    }
    flush();
}

void PlaybackTracker::flush() {
    if (hasTrack_ && listenedMs_ > 0) {
        persistSession();
    }
    resetSession();
}

void PlaybackTracker::discard() {
    if (playId_ > 0) stats_.removePlay(playId_);
    resetSession();
}

void PlaybackTracker::persistSession() {
    if (!hasTrack_ || listenedMs_ <= 0) return;
    if (playId_ <= 0) {
        playId_ = stats_.insertPlay(currentTrack_, listenedMs_, sessionStartMs_);
    } else {
        stats_.updatePlay(playId_, currentTrack_, listenedMs_);
    }
}

void PlaybackTracker::resetSession() {
    listenedMs_ = 0;
    lastPositionMs_ = -1;
    sessionStartMs_ = QDateTime::currentMSecsSinceEpoch();
    playId_ = -1;
}

void PlaybackTracker::beginSessionIfNeeded() {
    if (!hasTrack_) return;

    // Новая сессия после завершения трека начинается с момента нажатия Play,
    // а не с момента flush().
    if (listenedMs_ == 0 && lastPositionMs_ < 0) {
        sessionStartMs_ = QDateTime::currentMSecsSinceEpoch();
    }
}
