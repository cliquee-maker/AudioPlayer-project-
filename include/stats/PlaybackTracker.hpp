#pragma once

// ============================================================================
// PlaybackTracker — накопление реально прослушанного времени.
// Не зависит от AudioEngine/Qt Multimedia: App соединяет сигналы движка со
// слотами трекера, поэтому трекер можно тестировать без QMediaPlayer.
//
// Одна сессия = одно событие в ListeningStats. Смена трека, конец файла и
// выход из приложения вызывают flush(); короткие сессии (меньше порога)
// не записываются.
// ============================================================================

#include "library/Track.hpp"

#include <QObject>
#include <QtGlobal>

class ListeningStats;

class PlaybackTracker : public QObject {
    Q_OBJECT
public:
    explicit PlaybackTracker(ListeningStats& stats, QObject* parent = nullptr);
    ~PlaybackTracker() override;

public slots:
    void setCurrentTrack(const Track& track);
    void onPositionChanged(qint64 posMs);
    void onStateChanged(bool playing);
    void onMediaFinished();
    void flush();     // записать текущую сессию (смена трека, выход)
    void discard();   // сбросить без записи (стоп до порога)

private:
    qint64 recordThresholdMs() const;
    void resetSession();
    void beginSessionIfNeeded();

    ListeningStats& stats_;
    Track currentTrack_;
    bool hasTrack_ = false;
    bool playing_ = false;
    qint64 listenedMs_ = 0;
    qint64 lastPositionMs_ = -1;
    qint64 sessionStartMs_ = 0;
};
