#pragma once

// ============================================================================
// ApiCache — кэш JSON-ответов внешних API в общей stats.db.
//
// Таблица api_cache: (cache_key PRIMARY KEY, provider, payload, fetched_at_ms,
// expires_at_ms). Ключ — нормализованный path+query URL, поэтому User-Agent и
// порядок query-параметров не создают дублей.
// ============================================================================

#include "stats/StatsDatabase.hpp"

#include <QByteArray>
#include <QString>
#include <QUrl>

#include <filesystem>
#include <optional>

class ApiCache {
public:
    static constexpr int kMusicBrainzTtlDays = 30;
    static constexpr int kListenBrainzTtlDays = 7;

    explicit ApiCache(
        const std::filesystem::path& dbFile = pathFromDb(StatsDatabase::defaultPath()));
    ~ApiCache() = default;

    ApiCache(const ApiCache&) = delete;
    ApiCache& operator=(const ApiCache&) = delete;

    bool isReady() const;
    QString lastError() const;

    std::optional<QByteArray> get(const QString& provider, const QString& key);

    bool put(const QString& provider, const QString& key,
             const QByteArray& json, int ttlDays);

    int pruneExpired();

    // provider пустой — очистить весь api_cache.
    bool clear(const QString& provider = QString());

    // path + отсортированный query; без scheme/host/User-Agent.
    static QString keyForUrl(const QUrl& url);

private:
    static QString storageKey(const QString& provider, const QString& key);

    StatsDatabase database_;
    bool ready_ = false;
    QString lastError_;
};
