#include "lyrics/LrclibClient.hpp"

#include "api/ApiConfig.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>
#include <QVariant>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kTimeoutMs = 10'000;
constexpr qint64 kMaxResponseBytes = 2 * 1024 * 1024;
constexpr int kDurationMinSec = 1;
constexpr int kDurationMaxSec = 3600;

int durationSeconds(const Track& track) {
    if (track.durationMs <= 0) return 0;
    int seconds = static_cast<int>((track.durationMs + 500) / 1000);
    seconds = std::max(kDurationMinSec, std::min(kDurationMaxSec, seconds));
    return seconds;
}

QString statusError(int status) {
    if (status == 400) return QStringLiteral("Некорректный запрос к LRCLIB");
    if (status == 404) return QStringLiteral("Текст не найден");
    if (status == 429) return QStringLiteral("Слишком много запросов к LRCLIB");
    if (status >= 500) return QStringLiteral("Сервис LRCLIB временно недоступен");
    return QStringLiteral("Ошибка LRCLIB (код %1)").arg(status);
}

LyricsResult resultFromObject(const QJsonObject& object) {
    LyricsResult result;
    result.provider = QStringLiteral("lrclib");
    result.providerId = object.value(QStringLiteral("id")).toVariant().toLongLong();

    if (object.value(QStringLiteral("instrumental")).toBool()) {
        result.status = LyricsResult::Status::Instrumental;
        return result;
    }

    result.plain = object.value(QStringLiteral("plainLyrics")).toString();
    result.synced = object.value(QStringLiteral("syncedLyrics")).toString();
    if (result.plain.isEmpty() && result.synced.isEmpty()) {
        result.status = LyricsResult::Status::NotFound;
        result.error = QStringLiteral("Текст не найден");
    } else {
        result.status = LyricsResult::Status::Ok;
    }
    return result;
}

LyricsResult errorResult(const QString& message) {
    LyricsResult result;
    result.status = LyricsResult::Status::Error;
    result.provider = QStringLiteral("lrclib");
    result.error = message;
    return result;
}

}  // namespace

LrclibClient::LrclibClient(QObject* parent)
    : QObject(parent), manager_(new QNetworkAccessManager(this)) {}

LrclibClient::~LrclibClient() = default;

void LrclibClient::setHttpHandler(HttpHandler handler) {
    handler_ = std::move(handler);
}

void LrclibClient::setNetworkEnabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled_) cancel();
}

bool LrclibClient::networkEnabled() const {
    return enabled_;
}

void LrclibClient::setBaseUrl(const QUrl& base) {
    baseUrl_ = base;
}

void LrclibClient::setRetryPolicy(int maxRetries, int fallbackDelayMs) {
    maxRetries_ = std::max(0, maxRetries);
    fallbackDelayMs_ = std::max(0, fallbackDelayMs);
}

QUrl LrclibClient::getUrl(const QUrl& base, const Track& track) {
    QUrl url(base);
    url.setPath(QStringLiteral("/api/get"));

    QUrlQuery query;
    query.addQueryItem(QStringLiteral("artist_name"), track.artist.trimmed());
    query.addQueryItem(QStringLiteral("track_name"), track.title.trimmed());
    if (!track.album.trimmed().isEmpty()) {
        query.addQueryItem(QStringLiteral("album_name"), track.album.trimmed());
    }
    const int seconds = durationSeconds(track);
    if (seconds > 0) {
        query.addQueryItem(QStringLiteral("duration"), QString::number(seconds));
    }
    url.setQuery(query);
    return url;
}

QUrl LrclibClient::searchUrl(const QUrl& base, const Track& track) {
    QUrl url(base);
    url.setPath(QStringLiteral("/api/search"));

    QUrlQuery query;
    query.addQueryItem(QStringLiteral("track_name"), track.title.trimmed());
    query.addQueryItem(QStringLiteral("artist_name"), track.artist.trimmed());
    url.setQuery(query);
    return url;
}

LyricsResult LrclibClient::parseGetBody(int status, const QByteArray& body) {
    if (status == 404) {
        LyricsResult result;
        result.status = LyricsResult::Status::NotFound;
        result.provider = QStringLiteral("lrclib");
        result.error = statusError(status);
        return result;
    }
    if (status != 200) return errorResult(statusError(status));

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return errorResult(QStringLiteral("Некорректный ответ LRCLIB"));
    }
    return resultFromObject(document.object());
}

LyricsResult LrclibClient::parseSearchBody(const QByteArray& body, const Track& track) {
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
        return errorResult(QStringLiteral("Некорректный ответ LRCLIB"));
    }

    const QJsonArray results = document.array();
    const int expectedDuration = durationSeconds(track);
    const QString expectedArtist = lyricsNormalize(track.artist);

    int bestIndex = -1;
    double bestScore = 0.0;
    for (int i = 0; i < results.size(); ++i) {
        if (!results.at(i).isObject()) continue;
        const QJsonObject object = results.at(i).toObject();

        const int duration = object.value(QStringLiteral("duration")).toInt();
        if (expectedDuration > 0 && duration > 0 &&
            std::abs(duration - expectedDuration) > 2) {
            continue;
        }

        const QString artist =
            lyricsNormalize(object.value(QStringLiteral("artistName")).toString());
        const bool artistMatches = expectedArtist.isEmpty() || artist == expectedArtist;
        const double artistPenalty = artistMatches ? 0.0 : 1000.0;
        const double durationPenalty =
            (expectedDuration > 0 && duration > 0)
                ? std::abs(duration - expectedDuration)
                : 0.0;
        const double score = artistPenalty + durationPenalty;

        if (bestIndex < 0 || score < bestScore) {
            bestIndex = i;
            bestScore = score;
        }
    }

    if (bestIndex < 0) {
        LyricsResult result;
        result.status = LyricsResult::Status::NotFound;
        result.provider = QStringLiteral("lrclib");
        result.error = QStringLiteral("Текст не найден");
        return result;
    }
    return resultFromObject(results.at(bestIndex).toObject());
}

void LrclibClient::request(const Track& track) {
    ++generation_;
    if (activeReply_ != nullptr) {
        activeReply_->abort();
        activeReply_ = nullptr;
    }

    currentKey_ = lyricsCacheKey(track);

    if (track.artist.trimmed().isEmpty() || track.title.trimmed().isEmpty()) {
        emit finished(currentKey_,
                      errorResult(QStringLiteral("Недостаточно тегов для поиска текста")));
        return;
    }
    if (!enabled_) {
        emit finished(currentKey_,
                      errorResult(QStringLiteral("Сеть отключена. Текст будет загружен позже.")));
        return;
    }

    Track lightweight = track;
    lightweight.coverData.clear();
    startGet(lightweight, currentKey_, 0, generation_);
}

void LrclibClient::cancel() {
    ++generation_;
    currentKey_.clear();
    if (activeReply_ != nullptr) {
        activeReply_->abort();
        activeReply_ = nullptr;
    }
}

void LrclibClient::startGet(const Track& track, const QString& key, int attempt,
                            quint64 generation) {
    const QUrl url = getUrl(baseUrl_, track);
    auto done = [this, track, key, attempt, generation](const HttpReply& reply) {
        if (generation != generation_) return;

        if (reply.status == 429 || reply.status == 503) {
            const auto retry = [this, track, key, attempt, generation]() {
                startGet(track, key, attempt + 1, generation);
            };
            if (attempt < maxRetries_) {
                const int delay =
                    reply.retryAfterMs >= 0 ? reply.retryAfterMs : fallbackDelayMs_;
                QTimer::singleShot(delay, this, [this, generation, retry]() {
                    if (generation == generation_) retry();
                });
            } else {
                emit finished(key, errorResult(statusError(reply.status)));
            }
            return;
        }

        if (reply.status == 404) {
            startSearch(track, key, 0, generation);
            return;
        }

        if (!reply.error.isEmpty()) {
            emit finished(key, errorResult(reply.error));
            return;
        }

        emit finished(key, parseGetBody(reply.status, reply.body));    };

    if (handler_) {
        handler_(url, kTimeoutMs, done);
    } else {
        performNetworkGet(url, kTimeoutMs, done);
    }
}

void LrclibClient::startSearch(const Track& track, const QString& key, int attempt,
                               quint64 generation) {
    const QUrl url = searchUrl(baseUrl_, track);
    auto done = [this, track, key, attempt, generation](const HttpReply& reply) {
        if (generation != generation_) return;

        if (reply.status == 429 || reply.status == 503) {
            const auto retry = [this, track, key, attempt, generation]() {
                startSearch(track, key, attempt + 1, generation);
            };
            if (attempt < maxRetries_) {
                const int delay =
                    reply.retryAfterMs >= 0 ? reply.retryAfterMs : fallbackDelayMs_;
                QTimer::singleShot(delay, this, [this, generation, retry]() {
                    if (generation == generation_) retry();
                });
            } else {
                emit finished(key, errorResult(statusError(reply.status)));
            }
            return;
        }

        if (!reply.error.isEmpty()) {
            emit finished(key, errorResult(reply.error));
            return;
        }
        if (reply.status == 404) {
            LyricsResult result;
            result.status = LyricsResult::Status::NotFound;
            result.provider = QStringLiteral("lrclib");
            result.error = QStringLiteral("Текст не найден");
            emit finished(key, result);
            return;
        }

        emit finished(key, parseSearchBody(reply.body, track));
    };

    if (handler_) {
        handler_(url, kTimeoutMs, done);
    } else {
        performNetworkGet(url, kTimeoutMs, done);
    }
}

void LrclibClient::performNetworkGet(
    const QUrl& url, int timeoutMs,
    const std::function<void(const HttpReply&)>& done) {
    if (manager_ == nullptr) {
        HttpReply reply;
        reply.error = QStringLiteral("Сетевой менеджер недоступен");
        done(reply);
        return;
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromUtf8(kUserAgent));
    request.setRawHeader("Accept", "application/json");
    request.setTransferTimeout(timeoutMs);

    QNetworkReply* reply = manager_->get(request);
    activeReply_ = reply;

    // Не даём ответу разрастись в памяти: обрываем соединение при превышении.
    connect(reply, &QNetworkReply::downloadProgress, this,
            [reply](qint64 received, qint64) {
                if (received > kMaxResponseBytes) {
                    reply->setProperty("lyricsTooLarge", true);
                    reply->abort();
                }
            });

    connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
        HttpReply result;
        result.status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QVariant contentType =
            reply->header(QNetworkRequest::ContentTypeHeader);
        result.body = reply->readAll();

        if (reply->error() != QNetworkReply::NoError && result.status == 0) {
            result.error = reply->errorString();
        }
        if (reply->property("lyricsTooLarge").toBool() ||
            result.body.size() > kMaxResponseBytes) {
            result.error = QStringLiteral("Ответ LRCLIB слишком большой");
            result.body.clear();
        } else if (result.status == 200 &&
                   !contentType.toString().contains(QStringLiteral("json"),
                                                    Qt::CaseInsensitive)) {
            result.error = QStringLiteral("LRCLIB вернул не-JSON ответ");
        }

        bool ok = false;
        const int retryAfterSec = reply->rawHeader("Retry-After").toInt(&ok);
        if (ok) result.retryAfterMs = std::max(0, retryAfterSec) * 1000;

        if (activeReply_ == reply) activeReply_ = nullptr;
        reply->deleteLater();
        done(result);
    });
}
