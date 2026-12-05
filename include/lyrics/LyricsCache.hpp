#pragma once

// ============================================================================
// LyricsCache — кэш текстов в той же SQLite-БД, что статистика и API-кэш.
//
// Таблица lyrics_cache создаётся StatsDatabase (схема v1). Кэшируются только
// Ok/Instrumental/NotFound: ошибки не сохраняются, чтобы не «залипать» при
// временном сбое сети. TTL настраивается для тестов.
// ============================================================================

#include "lyrics/LyricsTypes.hpp"
#include "stats/StatsDatabase.hpp"

#include <QString>

#include <filesystem>
#include <optional>

class LyricsCache {
public:
    explicit LyricsCache(
        const std::filesystem::path& dbFile = pathFromDb(StatsDatabase::defaultPath()));
    ~LyricsCache() = default;

    LyricsCache(const LyricsCache&) = delete;
    LyricsCache& operator=(const LyricsCache&) = delete;

    bool isReady() const;
    QString lastError() const;

    // Возвращает запись, если она есть и ещё не просрочена.
    std::optional<LyricsResult> find(const QString& cacheKey);

    // Ошибки (Status::Error) не кэшируются.
    bool store(const QString& cacheKey, const Track& track, const LyricsResult& result);

    // Удаляет просроченные строки; возвращает количество удалённых.
    int removeExpired();

    bool clear();

    // Для тестов: 0 — запись сразу просрочена.
    void setTtlDays(int okDays, int notFoundDays);

private:
    int ttlDaysFor(LyricsResult::Status status) const;

    StatsDatabase database_;
    bool ready_ = false;
    QString lastError_;
    int okTtlDays_ = 30;
    int notFoundTtlDays_ = 7;
};
