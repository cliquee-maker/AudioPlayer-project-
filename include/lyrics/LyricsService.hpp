#pragma once

// ============================================================================
// LyricsService — фасад слоя текстов: кэш + LRCLIB + защита от гонок.
//
// request() не блокирует вызывающего. Сначала проверяется lyrics_cache;
// при промахе (и включённой сети) уходит асинхронный запрос в LrclibClient.
// Ответ применяется только к текущему треку: при быстром переключении чужой
// текст не показывается.
// ============================================================================

#include "lyrics/LrclibClient.hpp"
#include "lyrics/LyricsCache.hpp"
#include "lyrics/LyricsTypes.hpp"

#include <QObject>
#include <QTimer>

#include <filesystem>

class LyricsService : public QObject {
    Q_OBJECT
public:
    explicit LyricsService(QObject* parent = nullptr);
    explicit LyricsService(const std::filesystem::path& dbFile,
                           QObject* parent = nullptr);
    ~LyricsService() override;

    void setNetworkEnabled(bool enabled);
    bool networkEnabled() const;

    // nullptr-эквивалент: пустой Track.path очищает состояние.
    void request(const Track& track);
    void cancel();

    // Для тестов и настроек (ручная очистка кэша).
    LyricsCache& cache();
    LrclibClient& client();

signals:
    void lyricsLoading(const std::filesystem::path& path);
    void lyricsReady(const std::filesystem::path& path, const LyricsResult& result);

private slots:
    void onClientFinished(const QString& cacheKey, const LyricsResult& result);
    void cleanupExpired();

private:
    LyricsCache cache_;
    LrclibClient client_;
    QTimer cleanupTimer_;

    std::filesystem::path currentPath_;
    Track currentTrack_;
    QString currentKey_;
    QString inFlightKey_;
};
