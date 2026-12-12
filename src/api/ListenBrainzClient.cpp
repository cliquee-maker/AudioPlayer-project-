#include "api/ListenBrainzClient.hpp"

#include "api/MusicBrainzClient.hpp"

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSet>
#include <QUrlQuery>

#include <algorithm>
#include <memory>

namespace {

constexpr auto kProvider = "listenbrainz";
constexpr int kNotFoundTtlDays = 7;
constexpr auto kNotFoundPayload = "{\"__status\":\"not_found\"}";

QString cleanMbid(const QString& mbid) {
    return mbid.trimmed();
}

QString normalizedMode(const QString& mode) {
    const QString lower = mode.trimmed().toLower();
    if (lower == QStringLiteral("medium") || lower == QStringLiteral("hard")) {
        return lower;
    }
    return QStringLiteral("easy");
}

QStringList extractTagsFromArray(const QJsonArray& array) {
    QStringList raw;
    for (const QJsonValue& value : array) {
        if (!value.isObject()) continue;
        const QJsonObject obj = value.toObject();
        QString name = obj.value(QStringLiteral("tag")).toString();
        if (name.isEmpty()) name = obj.value(QStringLiteral("name")).toString();
        if (!name.trimmed().isEmpty()) raw.append(name);
    }
    return MusicBrainzClient::normalizeTagList(raw);
}

QStringList extractArtistTagsFromObject(const QJsonObject& obj) {
    QStringList collected;
    const QJsonValue tagsVal = obj.value(QStringLiteral("tags"));
    if (tagsVal.isArray()) {
        collected.append(extractTagsFromArray(tagsVal.toArray()));
    }
    const QJsonValue tagVal = obj.value(QStringLiteral("tag"));
    if (tagVal.isObject()) {
        const QJsonValue artistTagsVal =
            tagVal.toObject().value(QStringLiteral("artist"));
        if (artistTagsVal.isArray()) {
            collected.append(extractTagsFromArray(artistTagsVal.toArray()));
        }
    }
    return MusicBrainzClient::normalizeTagList(collected);
}

template <typename T, typename ParseFn>
void dispatchJsonArrayResponse(const HttpResult& result,
                               const std::function<void(const QList<T>&, const QString&)>& done,
                               ParseFn parseFn) {
    if (!done) return;
    if (!result.error.isEmpty()) {
        done({}, result.error);
        return;
    }
    if (result.status == 204) {
        done({}, QString());
        return;
    }
    if (result.status == 404) {
        done({}, QStringLiteral("Данные ListenBrainz не найдены"));
        return;
    }
    if (result.status != 200) {
        QString msg = QCoreApplication::translate(
            "App", "Ошибка ListenBrainz (код %1)");
        if (msg.isEmpty()) msg = QStringLiteral("Ошибка ListenBrainz (код %1)");
        msg = msg.arg(result.status);

        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(result.body, &parseError);
        if (parseError.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonObject obj = doc.object();
            QString serverError = obj.value(QStringLiteral("error")).toString().trimmed();
            if (serverError.isEmpty()) {
                serverError = obj.value(QStringLiteral("message")).toString().trimmed();
            }
            if (!serverError.isEmpty()) {
                msg += QStringLiteral(": ") + serverError;
            }
        }
        done({}, msg);
        return;
    }

    bool ok = false;
    const QList<T> items = parseFn(result.body, &ok);
    if (!ok) {
        done({}, QStringLiteral("Некорректный ответ ListenBrainz"));
        return;
    }
    done(items, QString());
}

}  // namespace

ListenBrainzClient::ListenBrainzClient(IHttpClient* http, RateLimiter* limiter,
                                       ApiCache* cache, QObject* parent)
    : QObject(parent), http_(http), limiter_(limiter), cache_(cache) {}

ListenBrainzClient::~ListenBrainzClient() {
    cancel();
}

void ListenBrainzClient::setBaseUrl(const QUrl& base) {
    baseUrl_ = base;
}

QUrl ListenBrainzClient::baseUrl() const {
    return baseUrl_;
}

void ListenBrainzClient::setToken(const QString& token) {
    token_ = token.trimmed();
}

QString ListenBrainzClient::token() const {
    return token_;
}

void ListenBrainzClient::cancel() {
    ++generation_;
    if (http_ != nullptr) http_->cancel();
}

QUrl ListenBrainzClient::similarViaLbRadioUrl(const QUrl& base,
                                              const QString& seedArtistMbid,
                                              const QString& mode,
                                              int maxSimilarArtists,
                                              int maxRecordingsPerArtist,
                                              int popBegin,
                                              int popEnd) {
    int low = std::clamp(popBegin, 0, 100);
    int high = std::clamp(popEnd, 0, 100);
    if (low > high) std::swap(low, high);

    QUrl url(base);
    url.setPath(QStringLiteral("/1/lb-radio/artist/%1")
                    .arg(cleanMbid(seedArtistMbid)));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("mode"), normalizedMode(mode));
    query.addQueryItem(QStringLiteral("max_similar_artists"),
                       QString::number(std::clamp(maxSimilarArtists, 1, 50)));
    query.addQueryItem(QStringLiteral("max_recordings_per_artist"),
                       QString::number(std::clamp(maxRecordingsPerArtist, 1, 25)));
    query.addQueryItem(QStringLiteral("pop_begin"), QString::number(low));
    query.addQueryItem(QStringLiteral("pop_end"), QString::number(high));
    url.setQuery(query);
    return url;
}

QUrl ListenBrainzClient::topRecordingsUrl(const QUrl& base,
                                          const QString& artistMbid) {
    QUrl url(base);
    url.setPath(QStringLiteral("/1/popularity/top-recordings-for-artist/%1")
                    .arg(cleanMbid(artistMbid)));
    return url;
}

QUrl ListenBrainzClient::topReleaseGroupsUrl(const QUrl& base,
                                             const QString& artistMbid) {
    QUrl url(base);
    url.setPath(QStringLiteral("/1/popularity/top-release-groups-for-artist/%1")
                    .arg(cleanMbid(artistMbid)));
    return url;
}

QUrl ListenBrainzClient::artistTagsUrl(const QUrl& base,
                                       const QStringList& artistMbids) {
    QStringList cleaned;
    for (const QString& mbid : artistMbids) {
        const QString trimmed = cleanMbid(mbid);
        if (!trimmed.isEmpty() && !cleaned.contains(trimmed)) {
            cleaned.append(trimmed);
        }
    }

    QUrl url(base);
    url.setPath(QStringLiteral("/1/metadata/artist/"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("artist_mbids"),
                       cleaned.join(QLatin1Char(',')));
    query.addQueryItem(QStringLiteral("inc"), QStringLiteral("tag"));
    url.setQuery(query);
    return url;
}

QList<LbSimilarArtist> ListenBrainzClient::parseLbRadioSimilar(
    const QByteArray& body, const QString& seedArtistMbid, bool* ok) {
    if (ok != nullptr) *ok = false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return {};
    }

    const QString seedKey = cleanMbid(seedArtistMbid).toLower();
    const QJsonObject root = document.object();
    QHash<QString, LbSimilarArtist> grouped;

    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        if (!it.value().isArray()) continue;
        const QJsonArray entries = it.value().toArray();
        const QString keyMbid = it.key().trimmed();

        for (const QJsonValue& val : entries) {
            if (!val.isObject()) continue;
            const QJsonObject obj = val.toObject();
            QString artistMbid =
                obj.value(QStringLiteral("similar_artist_mbid")).toString().trimmed();
            if (artistMbid.isEmpty()) artistMbid = keyMbid;
            if (artistMbid.isEmpty()) continue;
            if (!seedKey.isEmpty() && artistMbid.toLower() == seedKey) continue;

            const QString artistName =
                obj.value(QStringLiteral("similar_artist_name")).toString().trimmed();
            const QString recMbid =
                obj.value(QStringLiteral("recording_mbid")).toString().trimmed();
            const qint64 listens =
                obj.value(QStringLiteral("total_listen_count")).toInteger(0);

            const QString groupKey = artistMbid.toLower();
            LbSimilarArtist& item = grouped[groupKey];
            if (item.mbid.isEmpty()) item.mbid = artistMbid;
            if (item.name.isEmpty() && !artistName.isEmpty()) item.name = artistName;
            item.totalListenCount += std::max<qint64>(0, listens);
            if (!recMbid.isEmpty() && !item.recordingMbids.contains(recMbid)) {
                item.recordingMbids.append(recMbid);
            }
        }
    }

    QList<LbSimilarArtist> result;
    result.reserve(grouped.size());
    for (auto it = grouped.constBegin(); it != grouped.constEnd(); ++it) {
        if (!it.value().name.isEmpty()) result.append(it.value());
    }

    std::sort(result.begin(), result.end(),
              [](const LbSimilarArtist& a, const LbSimilarArtist& b) {
                  if (a.totalListenCount != b.totalListenCount) {
                      return a.totalListenCount > b.totalListenCount;
                  }
                  return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
              });

    if (ok != nullptr) *ok = true;
    return result;
}

QList<LbTopRecording> ListenBrainzClient::parseTopRecordings(
    const QByteArray& body, bool* ok) {
    if (ok != nullptr) *ok = false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
        return {};
    }

    QList<LbTopRecording> parsed;
    const QJsonArray array = document.array();
    for (const QJsonValue& val : array) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();

        LbTopRecording rec;
        rec.recordingMbid =
            obj.value(QStringLiteral("recording_mbid")).toString().trimmed();
        rec.title =
            obj.value(QStringLiteral("recording_name")).toString().trimmed();
        if (rec.title.isEmpty()) {
            rec.title = obj.value(QStringLiteral("title")).toString().trimmed();
        }
        if (rec.title.isEmpty()) continue;

        rec.releaseName =
            obj.value(QStringLiteral("release_name")).toString().trimmed();
        rec.releaseMbid =
            obj.value(QStringLiteral("release_mbid")).toString().trimmed();
        rec.artistName =
            obj.value(QStringLiteral("artist_name")).toString().trimmed();
        rec.totalListenCount =
            std::max<qint64>(0, obj.value(QStringLiteral("total_listen_count"))
                                    .toInteger(0));
        parsed.append(rec);
    }

    std::sort(parsed.begin(), parsed.end(),
              [](const LbTopRecording& a, const LbTopRecording& b) {
                  if (a.totalListenCount != b.totalListenCount) {
                      return a.totalListenCount > b.totalListenCount;
                  }
                  return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
              });

    QList<LbTopRecording> result;
    QSet<QString> seenTitles;
    for (const LbTopRecording& rec : parsed) {
        const QString key = rec.title.toLower();
        if (seenTitles.contains(key)) continue;
        seenTitles.insert(key);
        result.append(rec);
    }

    if (ok != nullptr) *ok = true;
    return result;
}

QList<LbReleaseGroup> ListenBrainzClient::parseTopReleaseGroups(
    const QByteArray& body, bool* ok) {
    if (ok != nullptr) *ok = false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
        return {};
    }

    QList<LbReleaseGroup> parsed;
    const QJsonArray array = document.array();
    for (const QJsonValue& val : array) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();

        QJsonObject rgObj = obj.value(QStringLiteral("release_group")).toObject();
        if (rgObj.isEmpty()) {
            rgObj = obj.value(QStringLiteral("release")).toObject();
        }

        LbReleaseGroup group;
        group.mbid =
            obj.value(QStringLiteral("release_group_mbid")).toString().trimmed();
        if (group.mbid.isEmpty()) {
            group.mbid = rgObj.value(QStringLiteral("mbid")).toString().trimmed();
        }
        group.title = rgObj.value(QStringLiteral("name")).toString().trimmed();
        if (group.title.isEmpty()) {
            group.title = obj.value(QStringLiteral("release_group_name"))
                              .toString()
                              .trimmed();
        }
        if (group.title.isEmpty()) continue;

        group.type = rgObj.value(QStringLiteral("type")).toString().trimmed();
        if (group.type.isEmpty()) {
            group.type = obj.value(QStringLiteral("type")).toString().trimmed();
        }
        group.date = rgObj.value(QStringLiteral("date")).toString().trimmed();
        if (group.date.isEmpty()) {
            group.date = obj.value(QStringLiteral("date")).toString().trimmed();
        }
        if (group.date.isEmpty()) {
            group.date = obj.value(QStringLiteral("first_release_date"))
                             .toString()
                             .trimmed();
        }
        group.totalListenCount =
            std::max<qint64>(0, obj.value(QStringLiteral("total_listen_count"))
                                    .toInteger(0));
        parsed.append(group);
    }

    std::sort(parsed.begin(), parsed.end(),
              [](const LbReleaseGroup& a, const LbReleaseGroup& b) {
                  if (a.totalListenCount != b.totalListenCount) {
                      return a.totalListenCount > b.totalListenCount;
                  }
                  return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
              });

    QList<LbReleaseGroup> result;
    QSet<QString> seenTitles;
    for (const LbReleaseGroup& group : parsed) {
        const QString key = group.title.toLower();
        if (seenTitles.contains(key)) continue;
        seenTitles.insert(key);
        result.append(group);
    }

    if (ok != nullptr) *ok = true;
    return result;
}

QList<LbArtistTags> ListenBrainzClient::parseArtistTags(const QByteArray& body,
                                                        bool* ok) {
    if (ok != nullptr) *ok = false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError) return {};

    QJsonArray array;
    if (document.isArray()) {
        array = document.array();
    } else if (document.isObject()) {
        const QJsonObject root = document.object();
        const QJsonValue artistsVal = root.value(QStringLiteral("artists"));
        if (!artistsVal.isArray()) return {};
        array = artistsVal.toArray();
    } else {
        return {};
    }

    QList<LbArtistTags> result;
    for (const QJsonValue& val : array) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        LbArtistTags entry;
        entry.mbid = obj.value(QStringLiteral("artist_mbid")).toString().trimmed();
        if (entry.mbid.isEmpty()) {
            entry.mbid = obj.value(QStringLiteral("mbid")).toString().trimmed();
        }
        entry.tags = extractArtistTagsFromObject(obj);
        if (!entry.mbid.isEmpty()) result.append(entry);
    }

    if (ok != nullptr) *ok = true;
    return result;
}

bool ListenBrainzClient::isNotFoundPayload(const QByteArray& payload) const {
    return payload == QByteArray(kNotFoundPayload);
}

QHash<QString, QString> ListenBrainzClient::requestHeaders() const {
    QHash<QString, QString> headers = HttpClient::jsonHeaders();
    if (!token_.isEmpty()) {
        headers.insert(QStringLiteral("Authorization"),
                       QStringLiteral("Token %1").arg(token_));
    }
    return headers;
}

void ListenBrainzClient::request(const QUrl& url, int ttlDays,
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
    const QHash<QString, QString> headers = requestHeaders();
    auto callback = std::make_shared<std::function<void(const HttpResult&)>>(
        std::move(done));

    auto perform = [this, url, ttlDays, generation, headers, callback]() {
        if (generation != generation_) return;
        http_->get(url, headers,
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

void ListenBrainzClient::handleResult(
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

void ListenBrainzClient::similarViaLbRadio(const QString& seedArtistMbid,
                                           SimilarArtistsCallback done,
                                           const QString& mode,
                                           int maxSimilarArtists,
                                           int maxRecordingsPerArtist,
                                           int popBegin,
                                           int popEnd) {
    const QString mbid = cleanMbid(seedArtistMbid);
    if (mbid.isEmpty()) {
        if (done) done({}, QStringLiteral("Пустой MBID артиста"));
        return;
    }

    const QUrl url = similarViaLbRadioUrl(baseUrl_, mbid, mode,
                                          maxSimilarArtists,
                                          maxRecordingsPerArtist,
                                          popBegin, popEnd);
    request(url, ApiCache::kListenBrainzTtlDays,
            [mbid, done](const HttpResult& result) {
                dispatchJsonArrayResponse<LbSimilarArtist>(
                    result, done,
                    [mbid](const QByteArray& body, bool* ok) {
                        return parseLbRadioSimilar(body, mbid, ok);
                    });
            });
}

void ListenBrainzClient::topRecordingsForArtist(const QString& artistMbid,
                                                TopRecordingsCallback done) {
    const QString mbid = cleanMbid(artistMbid);
    if (mbid.isEmpty()) {
        if (done) done({}, QStringLiteral("Пустой MBID артиста"));
        return;
    }

    request(topRecordingsUrl(baseUrl_, mbid), ApiCache::kListenBrainzTtlDays,
            [done](const HttpResult& result) {
                dispatchJsonArrayResponse<LbTopRecording>(
                    result, done, &ListenBrainzClient::parseTopRecordings);
            });
}

void ListenBrainzClient::topReleaseGroupsForArtist(
    const QString& artistMbid, TopReleaseGroupsCallback done) {
    const QString mbid = cleanMbid(artistMbid);
    if (mbid.isEmpty()) {
        if (done) done({}, QStringLiteral("Пустой MBID артиста"));
        return;
    }

    request(topReleaseGroupsUrl(baseUrl_, mbid), ApiCache::kListenBrainzTtlDays,
            [done](const HttpResult& result) {
                dispatchJsonArrayResponse<LbReleaseGroup>(
                    result, done, &ListenBrainzClient::parseTopReleaseGroups);
            });
}

void ListenBrainzClient::artistTags(const QStringList& artistMbids,
                                    ArtistTagsCallback done) {
    const QUrl url = artistTagsUrl(baseUrl_, artistMbids);
    if (QUrlQuery(url).queryItemValue(QStringLiteral("artist_mbids")).isEmpty()) {
        if (done) done({}, QStringLiteral("Пустой список MBID артистов"));
        return;
    }

    request(url, ApiCache::kMusicBrainzTtlDays,
            [done](const HttpResult& result) {
                dispatchJsonArrayResponse<LbArtistTags>(
                    result, done, &ListenBrainzClient::parseArtistTags);
            });
}
