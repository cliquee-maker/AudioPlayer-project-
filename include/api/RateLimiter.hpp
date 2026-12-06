#pragma once

// ============================================================================
// RateLimiter — последовательная очередь запросов с минимальным интервалом.
//
// Нужен для бесплатных API: MusicBrainz/ListenBrainz ~1 запрос/с, LRCLIB —
// не чаще ~90/мин. Планирование через QTimer, без sleep и без блокировки UI.
// ============================================================================

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QTimer>

#include <functional>

class RateLimiter : public QObject {
    Q_OBJECT
public:
    static constexpr int kMusicBrainzIntervalMs = 1100;
    static constexpr int kListenBrainzIntervalMs = 1100;
    static constexpr int kLrclibIntervalMs = 350;

    explicit RateLimiter(int intervalMs = kMusicBrainzIntervalMs,
                         QObject* parent = nullptr);

    void setIntervalMs(int ms);
    int intervalMs() const;

    // Задача выполняется в потоке limiter'а не раньше следующего слота.
    void submit(std::function<void()> task);

    int pending() const;
    void clear();

private:
    void scheduleNext();
    void dispatchNext();

    QTimer timer_;
    QElapsedTimer clock_;
    QList<std::function<void()>> queue_;
    int intervalMs_ = kMusicBrainzIntervalMs;
    qint64 lastStartMs_ = 0;
};
