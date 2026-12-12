#include "api/MusicBrainzClient.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QUrlQuery>

#include <algorithm>
#include <memory>

namespace {

constexpr auto kProvider = "musicbrainz";
constexpr int kPositiveTtlDays = 30;
constexpr int kNotFoundTtlDays = 7;
constexpr auto kNotFoundPayload = "{\"__status\":\"not_found\"}";
constexpr int kMaxLimit = 100;

QStringList namesFromJsonArray(const QJsonArray& array) {
    QStringList names;
    for (const QJsonValue& value : array) {
        const QString name = value.isObject()
            ? value.toObject().value(QStringLiteral("name")).toString()
            : value.toString();
        if (!name.trimmed().isEmpty()) names.append(name);
    }
    return names;
}

QString joinArtistCredit(const QJsonArray& credit) {
    QString result;
    for (const QJsonValue& value : credit) {
        if (!value.isObject()) continue;
        const QJsonObject object = value.toObject();
        result += object.value(QStringLiteral("name")).toString();
        result += object.value(QStringLiteral("joinphrase")).toString();
    }
    return result;
}

QString mbidPath(const QString& mbid) {
    return mbid.trimmed();
}

QUrl setStandardQuery(const QUrl& base, const QString& path,
                      QUrlQuery query) {
    QUrl url(base);
    url.setPath(path);
    query.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    url.setQuery(query);
    return url;
}

}  // namespace

MusicBrainzClient::MusicBrainzClient(IHttpClient* http, RateLimiter* limiter,
                                     ApiCache* cache, QObject* parent)
    : QObject(parent), http_(http), limiter_(limiter), cache_(cache) {}

MusicBrainzClient::~MusicBrainzClient() {
    cancel();
}

void MusicBrainzClient::setMinScore(int score) {
    minScore_ = std::clamp(score, 0, 100);
}

int MusicBrainzClient::minScore() const {
    return minScore_;
}

void MusicBrainzClient::setBaseUrl(const QUrl& base) {
    baseUrl_ = base;
}

QUrl MusicBrainzClient::baseUrl() const {
    return baseUrl_;
}

void MusicBrainzClient::cancel() {
    ++generation_;
    if (http_ != nullptr) http_->cancel();
}

QStringList MusicBrainzClient::normalizeTagList(const QStringList& values) {
    QStringList result;
    for (const QString& value : values) {
        const QString normalized = value.trimmed().toLower();
        if (!normalized.isEmpty() && !result.contains(normalized)) {
            result.append(normalized);
        }
    }
    return result;
}

QUrl MusicBrainzClient::searchArtistUrl(const QUrl& base, const QString& name,
                                       int limit) {
    QUrlQuery query;
    query.addQueryItem(
        QStringLiteral("query"),
        QStringLiteral("artist:\"%1\"").arg(name.trimmed()));
    query.addQueryItem(QStringLiteral("limit"),
                       QString::number(std::clamp(limit, 1, kMaxLimit)));
    return setStandardQuery(base, QStringLiteral("/ws/2/artist/"), query);
}

QUrl MusicBrainzClient::artistInfoUrl(const QUrl& base, const QString& mbid) {
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("inc"),
                       QStringLiteral("genres+tags+url-rels+artist-rels"));
    return setStandardQuery(
        base, QStringLiteral("/ws/2/artist/%1").arg(mbidPath(mbid)), query);
}

QUrl MusicBrainzClient::recordingInfoUrl(const QUrl& base, const QString& mbid) {
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("inc"),
                       QStringLiteral("genres+tags+artist-credits+releases"));
    return setStandardQuery(
        base, QStringLiteral("/ws/2/recording/%1").arg(mbidPath(mbid)), query);
}

QUrl MusicBrainzClient::releaseGroupsUrl(const QUrl& base,
                                         const QString& artistMbid, int limit) {
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("artist"), mbidPath(artistMbid));
    query.addQueryItem(QStringLiteral("inc"), QStringLiteral("genres+tags"));
    query.addQueryItem(QStringLiteral("limit"),
                       QString::number(std::clamp(limit, 1, kMaxLimit)));
    return setStandardQuery(base, QStringLiteral("/ws/2/release-group/"), query);
}

QUrl MusicBrainzClient::searchRecordingUrl(const QUrl& base,
                                           const QString& title,
                                           const QString& artist, int limit) {
    QUrlQuery query;
    query.addQueryItem(
        QStringLiteral("query"),
        QStringLiteral("recording:\"%1\" AND artist:\"%2\"")
            .arg(title.trimmed(), artist.trimmed()));
    query.addQueryItem(QStringLiteral("limit"),
                       QString::number(std::clamp(limit, 1, kMaxLimit)));
    return setStandardQuery(base, QStringLiteral("/ws/2/recording/"), query);
}

QList<MbArtistMatch> MusicBrainzClient::parseArtistMatches(
    const QByteArray& body, bool* ok) {
    if (ok != nullptr) *ok = false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return {};
    }

    QList<MbArtistMatch> result;
    const QJsonArray artists =
        document.object().value(QStringLiteral("artists")).toArray();
    for (const QJsonValue& value : artists) {
        if (!value.isObject()) continue;
        const QJsonObject object = value.toObject();

        MbArtistMatch match;
        match.mbid = object.value(QStringLiteral("id")).toString();
        match.name = object.value(QStringLiteral("name")).toString();
        match.score = object.value(QStringLiteral("score")).toInt();
        match.type = object.value(QStringLiteral("type")).toString();
        match.country = object.value(QStringLiteral("country")).toString();
        if (!match.mbid.isEmpty() || !match.name.isEmpty()) {
            result.append(match);
        }
    }
    if (ok != nullptr) *ok = true;
    return result;
}

MbArtistInfo MusicBrainzClient::parseArtistInfo(const QByteArray& body) {
    MbArtistInfo info;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        info.error = QStringLiteral("Некорректный ответ MusicBrainz");
        return info;
    }

    const QJsonObject object = document.object();
    info.mbid = object.value(QStringLiteral("id")).toString();
    info.name = object.value(QStringLiteral("name")).toString();
    info.type = object.value(QStringLiteral("type")).toString().trimmed();
    info.genres = normalizeTagList(
        namesFromJsonArray(object.value(QStringLiteral("genres")).toArray()));
    info.tags = normalizeTagList(
        namesFromJsonArray(object.value(QStringLiteral("tags")).toArray()));

    const QJsonArray relations =
        object.value(QStringLiteral("relations")).toArray();
    for (const QJsonValue& value : relations) {
        if (!value.isObject()) continue;
        const QJsonObject relObj = value.toObject();
        const QJsonValue artistVal = relObj.value(QStringLiteral("artist"));
        if (!artistVal.isObject()) continue;
        const QJsonObject artistObj = artistVal.toObject();

        MbArtistRelation rel;
        rel.mbid = artistObj.value(QStringLiteral("id")).toString();
        rel.name = artistObj.value(QStringLiteral("name")).toString();
        rel.artistType =
            artistObj.value(QStringLiteral("type")).toString().trimmed();
        rel.type = relObj.value(QStringLiteral("type"))
                       .toString()
                       .trimmed()
                       .toLower();
        rel.direction = relObj.value(QStringLiteral("direction"))
                            .toString()
                            .trimmed()
                            .toLower();
        rel.ended = relObj.value(QStringLiteral("ended")).toBool(false);
        if (!rel.mbid.isEmpty() || !rel.name.isEmpty()) {
            info.relations.append(rel);
        }
    }

    info.found = !info.mbid.isEmpty() || !info.name.isEmpty();
    if (!info.found) info.error = QStringLiteral("Артист не найден");
    return info;
}

MbRecordingInfo MusicBrainzClient::parseRecordingInfo(const QByteArray& body) {
    MbRecordingInfo info;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        info.error = QStringLiteral("Некорректный ответ MusicBrainz");
        return info;
    }

    const QJsonObject object = document.object();
    info.mbid = object.value(QStringLiteral("id")).toString();
    info.title = object.value(QStringLiteral("title")).toString();
    info.genres = normalizeTagList(
        namesFromJsonArray(object.value(QStringLiteral("genres")).toArray()));
    info.tags = normalizeTagList(
        namesFromJsonArray(object.value(QStringLiteral("tags")).toArray()));
    info.found = !info.mbid.isEmpty() || !info.title.isEmpty();
    if (!info.found) info.error = QStringLiteral("Запись не найдена");
    return info;
}

QList<MbRecordingMatch> MusicBrainzClient::parseRecordingMatches(
    const QByteArray& body, bool* ok) {
    if (ok != nullptr) *ok = false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return {};
    }

    QList<MbRecordingMatch> result;
    const QJsonArray recordings =
        document.object().value(QStringLiteral("recordings")).toArray();
    for (const QJsonValue& value : recordings) {
        if (!value.isObject()) continue;
        const QJsonObject object = value.toObject();

        MbRecordingMatch match;
        match.mbid = object.value(QStringLiteral("id")).toString();
        match.title = object.value(QStringLiteral("title")).toString();
        match.artistCredit = joinArtistCredit(
            object.value(QStringLiteral("artist-credit")).toArray());
        match.score = object.value(QStringLiteral("score")).toInt();
        if (!match.mbid.isEmpty() || !match.title.isEmpty()) {
            result.append(match);
        }
    }
    if (ok != nullptr) *ok = true;
    return result;
}

QList<MbReleaseGroup> MusicBrainzClient::parseReleaseGroups(
    const QByteArray& body, bool* ok) {
    if (ok != nullptr) *ok = false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return {};
    }

    QList<MbReleaseGroup> result;
    const QJsonArray groups = document.object()
                                  .value(QStringLiteral("release-groups"))
                                  .toArray();
    for (const QJsonValue& value : groups) {
        if (!value.isObject()) continue;
        const QJsonObject object = value.toObject();

        MbReleaseGroup group;
        group.mbid = object.value(QStringLiteral("id")).toString();
        group.title = object.value(QStringLiteral("title")).toString();
        group.primaryType =
            object.value(QStringLiteral("primary-type")).toString();
        group.firstReleaseDate =
            object.value(QStringLiteral("first-release-date")).toString();
        group.genres = normalizeTagList(
            namesFromJsonArray(object.value(QStringLiteral("genres")).toArray()));
        group.tags = normalizeTagList(
            namesFromJsonArray(object.value(QStringLiteral("tags")).toArray()));
        if (!group.mbid.isEmpty() || !group.title.isEmpty()) {
            result.append(group);
        }
    }
    if (ok != nullptr) *ok = true;
    return result;
}

bool MusicBrainzClient::isNotFoundPayload(const QByteArray& payload) const {
    return payload == QByteArray(kNotFoundPayload);
}

void MusicBrainzClient::request(const QUrl& url, int ttlDays,
                                std::function<void(const HttpResult&)> done) {
    const QString key = ApiCache::keyForUrl(url);

    if (cache_ != nullptr) {
        if (const auto payload = cache_->get(QString::fromLatin1(kProvider), key)) {
            HttpResult cached;
            cached.status = isNotFoundPayload(*payload) ? 404 : 200;
            cached.body = *payload;
            done(cached);
            return;
        }
    }

    if (http_ == nullptr) {
        HttpResult result;
        result.error = QStringLiteral("HTTP-клиент не задан");
        done(result);
        return;
    }

    const quint64 generation = ++generation_;
    auto callback = std::make_shared<std::function<void(const HttpResult&)>>(
        std::move(done));

    auto perform = [this, url, ttlDays, generation, callback]() {
        if (generation != generation_) return;
        http_->get(url, HttpClient::jsonHeaders(),
                   [this, url, ttlDays, generation, callback](
                       const HttpResult& result) {
                       handleResult(url, ttlDays, generation, *callback, result);
                   });
    };

    if (limiter_ != nullptr) {
        limiter_->submit(perform);
    } else {
        perform();
    }
}

void MusicBrainzClient::handleResult(
    const QUrl& url, int ttlDays, quint64 generation,
    const std::function<void(const HttpResult&)>& done,
    const HttpResult& result) {
    if (generation != generation_) return;

    if (result.error.isEmpty() && cache_ != nullptr) {
        const QString key = ApiCache::keyForUrl(url);
        if (result.status == 200) {
            cache_->put(QString::fromLatin1(kProvider), key, result.body,
                        ttlDays);
        } else if (result.status == 404) {
            cache_->put(QString::fromLatin1(kProvider), key,
                        QByteArray(kNotFoundPayload), kNotFoundTtlDays);
        }
    }

    done(result);
}

void MusicBrainzClient::searchArtist(const QString& name,
                                     ArtistMatchesCallback done) {
    if (name.trimmed().isEmpty()) {
        if (done) done({}, QStringLiteral("Пустое имя артиста"));
        return;
    }

    request(searchArtistUrl(baseUrl_, name), kPositiveTtlDays,
            [this, done](const HttpResult& result) {
                if (!done) return;
                if (!result.error.isEmpty()) {
                    done({}, result.error);
                    return;
                }
                if (result.status == 404) {
                    done({}, QStringLiteral("Артист не найден"));
                    return;
                }
                if (result.status != 200) {
                    done({}, QStringLiteral("Ошибка MusicBrainz (код %1)")
                                .arg(result.status));
                    return;
                }

                bool ok = false;
                QList<MbArtistMatch> matches =
                    parseArtistMatches(result.body, &ok);
                if (!ok) {
                    done({}, QStringLiteral("Некорректный ответ MusicBrainz"));
                    return;
                }

                matches.erase(
                    std::remove_if(matches.begin(), matches.end(),
                                   [this](const MbArtistMatch& match) {
                                       return match.score < minScore_;
                                   }),
                    matches.end());
                std::sort(matches.begin(), matches.end(),
                          [](const MbArtistMatch& a, const MbArtistMatch& b) {
                              return a.score > b.score;
                          });
                done(matches, QString());
            });
}

void MusicBrainzClient::artistInfo(const QString& mbid,
                                   ArtistInfoCallback done) {
    if (mbid.trimmed().isEmpty()) {
        MbArtistInfo info;
        info.error = QStringLiteral("Пустой MBID артиста");
        if (done) done(info);
        return;
    }

    request(artistInfoUrl(baseUrl_, mbid), kPositiveTtlDays,
            [done](const HttpResult& result) {
                if (!done) return;
                if (!result.error.isEmpty()) {
                    MbArtistInfo info;
                    info.error = result.error;
                    done(info);
                    return;
                }
                if (result.status == 404) {
                    MbArtistInfo info;
                    info.error = QStringLiteral("Артист не найден");
                    done(info);
                    return;
                }
                if (result.status != 200) {
                    MbArtistInfo info;
                    info.error = QStringLiteral("Ошибка MusicBrainz (код %1)")
                                     .arg(result.status);
                    done(info);
                    return;
                }
                done(parseArtistInfo(result.body));
            });
}

void MusicBrainzClient::recordingInfo(const QString& mbid,
                                      RecordingInfoCallback done) {
    if (mbid.trimmed().isEmpty()) {
        MbRecordingInfo info;
        info.error = QStringLiteral("Пустой MBID записи");
        if (done) done(info);
        return;
    }

    request(recordingInfoUrl(baseUrl_, mbid), kPositiveTtlDays,
            [done](const HttpResult& result) {
                if (!done) return;
                if (!result.error.isEmpty()) {
                    MbRecordingInfo info;
                    info.error = result.error;
                    done(info);
                    return;
                }
                if (result.status == 404) {
                    MbRecordingInfo info;
                    info.error = QStringLiteral("Запись не найдена");
                    done(info);
                    return;
                }
                if (result.status != 200) {
                    MbRecordingInfo info;
                    info.error = QStringLiteral("Ошибка MusicBrainz (код %1)")
                                     .arg(result.status);
                    done(info);
                    return;
                }
                done(parseRecordingInfo(result.body));
            });
}

void MusicBrainzClient::releaseGroups(const QString& artistMbid,
                                      ReleaseGroupsCallback done) {
    if (artistMbid.trimmed().isEmpty()) {
        if (done) done({}, QStringLiteral("Пустой MBID артиста"));
        return;
    }

    request(releaseGroupsUrl(baseUrl_, artistMbid), kPositiveTtlDays,
            [done](const HttpResult& result) {
                if (!done) return;
                if (!result.error.isEmpty()) {
                    done({}, result.error);
                    return;
                }
                if (result.status == 404) {
                    done({}, QStringLiteral("Артист не найден"));
                    return;
                }
                if (result.status != 200) {
                    done({}, QStringLiteral("Ошибка MusicBrainz (код %1)")
                                .arg(result.status));
                    return;
                }
                bool ok = false;
                const QList<MbReleaseGroup> groups =
                    parseReleaseGroups(result.body, &ok);
                if (!ok) {
                    done({}, QStringLiteral("Некорректный ответ MusicBrainz"));
                    return;
                }
                done(groups, QString());
            });
}

void MusicBrainzClient::searchRecording(const QString& title,
                                        const QString& artist,
                                        RecordingMatchesCallback done) {
    if (title.trimmed().isEmpty() || artist.trimmed().isEmpty()) {
        if (done) done({}, QStringLiteral("Нужны название и артист"));
        return;
    }

    request(searchRecordingUrl(baseUrl_, title, artist), kPositiveTtlDays,
            [this, done](const HttpResult& result) {
                if (!done) return;
                if (!result.error.isEmpty()) {
                    done({}, result.error);
                    return;
                }
                if (result.status == 404) {
                    done({}, QStringLiteral("Запись не найдена"));
                    return;
                }
                if (result.status != 200) {
                    done({}, QStringLiteral("Ошибка MusicBrainz (код %1)")
                                .arg(result.status));
                    return;
                }

                bool ok = false;
                QList<MbRecordingMatch> matches =
                    parseRecordingMatches(result.body, &ok);
                if (!ok) {
                    done({}, QStringLiteral("Некорректный ответ MusicBrainz"));
                    return;
                }

                matches.erase(
                    std::remove_if(matches.begin(), matches.end(),
                                   [this](const MbRecordingMatch& match) {
                                       return match.score < minScore_;
                                   }),
                    matches.end());
                std::sort(matches.begin(), matches.end(),
                          [](const MbRecordingMatch& a,
                             const MbRecordingMatch& b) {
                              return a.score > b.score;
                          });
                done(matches, QString());
            });
}
