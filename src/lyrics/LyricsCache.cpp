#include "lyrics/LyricsCache.hpp"

#include <QDateTime>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace {

constexpr qint64 kDayMs = 24LL * 60LL * 60LL * 1000LL;

}  // namespace

LyricsCache::LyricsCache(const std::filesystem::path& dbFile) : database_(dbFile) {
    QString error;
    if (!database_.open(&error)) {
        lastError_ = error;
        return;
    }
    if (!database_.migrate(&error)) {
        lastError_ = error;
        return;
    }
    ready_ = true;
}

bool LyricsCache::isReady() const {
    return ready_;
}

QString LyricsCache::lastError() const {
    return lastError_;
}

int LyricsCache::ttlDaysFor(LyricsResult::Status status) const {
    return status == LyricsResult::Status::NotFound ? notFoundTtlDays_ : okTtlDays_;
}

void LyricsCache::setTtlDays(int okDays, int notFoundDays) {
    okTtlDays_ = std::max(0, okDays);
    notFoundTtlDays_ = std::max(0, notFoundDays);
}

std::optional<LyricsResult> LyricsCache::find(const QString& cacheKey) {
    if (!ready_ || cacheKey.isEmpty()) return std::nullopt;

    QSqlQuery query(database_.db());
    query.prepare(QStringLiteral(
        "SELECT provider, status, plain, synced, provider_id, expires_at_ms "
        "FROM lyrics_cache WHERE cache_key = :key"));
    query.bindValue(QStringLiteral(":key"), cacheKey);
    if (!query.exec()) {
        lastError_ = query.lastError().text();
        return std::nullopt;
    }
    if (!query.next()) return std::nullopt;

    const qint64 expiresAt = query.value(5).toLongLong();
    if (expiresAt <= QDateTime::currentMSecsSinceEpoch()) return std::nullopt;

    LyricsResult result;
    result.provider = query.value(0).toString();
    result.status = lyricsStatusFromDb(query.value(1).toString());
    result.plain = query.value(2).toString();
    result.synced = query.value(3).toString();
    result.providerId = query.value(4).isNull() ? 0 : query.value(4).toLongLong();

    if (result.status == LyricsResult::Status::Error) return std::nullopt;
    return result;
}

bool LyricsCache::store(const QString& cacheKey, const Track& track,
                        const LyricsResult& result) {
    if (!ready_ || cacheKey.isEmpty()) return false;
    if (result.status == LyricsResult::Status::Error) return false;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 expiresAt = nowMs + ttlDaysFor(result.status) * kDayMs;

    QSqlQuery query(database_.db());
    query.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO lyrics_cache("
        " cache_key, artist, title, album, duration_s, provider, status,"
        " plain, synced, provider_id, fetched_at_ms, expires_at_ms) "
        "VALUES (:key, :artist, :title, :album, :duration, :provider, :status,"
        "        :plain, :synced, :provider_id, :fetched, :expires)"));
    query.bindValue(QStringLiteral(":key"), cacheKey);
    query.bindValue(QStringLiteral(":artist"), track.artist.trimmed());
    query.bindValue(QStringLiteral(":title"), track.title.trimmed());
    query.bindValue(QStringLiteral(":album"), track.album.trimmed());
    query.bindValue(QStringLiteral(":duration"),
                    static_cast<int>(track.durationMs / 1000));
    query.bindValue(QStringLiteral(":provider"),
                    result.provider.isEmpty() ? QStringLiteral("lrclib")
                                              : result.provider);
    query.bindValue(QStringLiteral(":status"), lyricsStatusToDb(result.status));
    query.bindValue(QStringLiteral(":plain"),
                    result.plain.isEmpty() ? QVariant() : QVariant(result.plain));
    query.bindValue(QStringLiteral(":synced"),
                    result.synced.isEmpty() ? QVariant() : QVariant(result.synced));
    query.bindValue(QStringLiteral(":provider_id"),
                    result.providerId == 0 ? QVariant() : QVariant(result.providerId));
    query.bindValue(QStringLiteral(":fetched"), nowMs);
    query.bindValue(QStringLiteral(":expires"), expiresAt);

    if (!query.exec()) {
        lastError_ = query.lastError().text();
        return false;
    }
    return true;
}

int LyricsCache::removeExpired() {
    if (!ready_) return 0;

    QSqlQuery query(database_.db());
    query.prepare(QStringLiteral(
        "DELETE FROM lyrics_cache WHERE expires_at_ms <= :now"));
    query.bindValue(QStringLiteral(":now"), QDateTime::currentMSecsSinceEpoch());
    if (!query.exec()) {
        lastError_ = query.lastError().text();
        return 0;
    }
    return std::max(0, query.numRowsAffected());
}

bool LyricsCache::clear() {
    if (!ready_) return false;

    QSqlQuery query(database_.db());
    if (!query.exec(QStringLiteral("DELETE FROM lyrics_cache"))) {
        lastError_ = query.lastError().text();
        return false;
    }
    return true;
}
