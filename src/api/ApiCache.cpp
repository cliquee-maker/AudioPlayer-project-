#include "api/ApiCache.hpp"

#include <QDateTime>
#include <QSqlError>
#include <QSqlQuery>
#include <QUrlQuery>
#include <QVariant>

#include <algorithm>

namespace {

constexpr qint64 kDayMs = 24LL * 60LL * 60LL * 1000LL;

}  // namespace

ApiCache::ApiCache(const std::filesystem::path& dbFile) : database_(dbFile) {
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

bool ApiCache::isReady() const {
    return ready_;
}

QString ApiCache::lastError() const {
    return lastError_;
}

QString ApiCache::keyForUrl(const QUrl& url) {
    QUrlQuery query(url);
    auto items = query.queryItems(QUrl::FullyEncoded);
    std::sort(items.begin(), items.end(),
              [](const QPair<QString, QString>& a,
                 const QPair<QString, QString>& b) {
                  if (a.first != b.first) return a.first < b.first;
                  return a.second < b.second;
              });

    QUrlQuery normalized;
    normalized.setQueryItems(items);
    const QString queryString = normalized.query(QUrl::FullyEncoded);
    const QString path = url.path(QUrl::FullyEncoded);
    return queryString.isEmpty() ? path : path + QLatin1Char('?') + queryString;
}

QString ApiCache::storageKey(const QString& provider, const QString& key) {
    return provider + QChar(0x1F) + key;
}

std::optional<QByteArray> ApiCache::get(const QString& provider,
                                        const QString& key) {
    if (!ready_ || key.isEmpty()) return std::nullopt;

    QSqlQuery query(database_.db());
    query.prepare(QStringLiteral(
        "SELECT payload, expires_at_ms FROM api_cache WHERE cache_key = :key"));
    query.bindValue(QStringLiteral(":key"), storageKey(provider, key));
    if (!query.exec()) {
        lastError_ = query.lastError().text();
        return std::nullopt;
    }
    if (!query.next()) return std::nullopt;

    if (query.value(1).toLongLong() <= QDateTime::currentMSecsSinceEpoch()) {
        return std::nullopt;
    }
    return query.value(0).toString().toUtf8();
}

bool ApiCache::put(const QString& provider, const QString& key,
                   const QByteArray& json, int ttlDays) {
    if (!ready_ || key.isEmpty()) return false;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 expiresAt = nowMs + std::max(0, ttlDays) * kDayMs;

    QSqlQuery query(database_.db());
    query.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO api_cache("
        " cache_key, provider, payload, fetched_at_ms, expires_at_ms) "
        "VALUES (:key, :provider, :payload, :fetched, :expires)"));
    query.bindValue(QStringLiteral(":key"), storageKey(provider, key));
    query.bindValue(QStringLiteral(":provider"), provider);
    query.bindValue(QStringLiteral(":payload"), QString::fromUtf8(json));
    query.bindValue(QStringLiteral(":fetched"), nowMs);
    query.bindValue(QStringLiteral(":expires"), expiresAt);

    if (!query.exec()) {
        lastError_ = query.lastError().text();
        return false;
    }
    return true;
}

int ApiCache::pruneExpired() {
    if (!ready_) return 0;

    QSqlQuery query(database_.db());
    query.prepare(QStringLiteral(
        "DELETE FROM api_cache WHERE expires_at_ms <= :now"));
    query.bindValue(QStringLiteral(":now"), QDateTime::currentMSecsSinceEpoch());
    if (!query.exec()) {
        lastError_ = query.lastError().text();
        return 0;
    }
    return std::max(0, query.numRowsAffected());
}

bool ApiCache::clear(const QString& provider) {
    if (!ready_) return false;

    QSqlQuery query(database_.db());
    if (provider.isEmpty()) {
        if (!query.exec(QStringLiteral("DELETE FROM api_cache"))) {
            lastError_ = query.lastError().text();
            return false;
        }
        return true;
    }

    query.prepare(QStringLiteral("DELETE FROM api_cache WHERE provider = :provider"));
    query.bindValue(QStringLiteral(":provider"), provider);
    if (!query.exec()) {
        lastError_ = query.lastError().text();
        return false;
    }
    return true;
}
