#pragma once

// ============================================================================
// ListenBrainzClient — клиент ListenBrainz API (блок D3).
//
// Публичные эндпоинты (похожие артисты через LB Radio, популярные релизы и
// треки артиста, теги артистов) работают без токена. При наличии токена
// добавляется заголовок Authorization: Token <token>.
//
// Запросы идут через IHttpClient, RateLimiter (1 запрос/с) и кэшируются в
// ApiCache (7 дней для LB Radio/популярности, 30 дней для тегов, 7 дней для 404).
// ============================================================================

#include "api/ApiCache.hpp"
#include "api/HttpClient.hpp"
#include "api/RateLimiter.hpp"

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>

struct LbSimilarArtist {
    QString mbid;
    QString name;
    qint64 totalListenCount = 0;
    QStringList recordingMbids;
};

struct LbTopRecording {
    QString recordingMbid;
    QString title;
    QString releaseName;
    QString releaseMbid;
    QString artistName;
    qint64 totalListenCount = 0;
};

struct LbReleaseGroup {
    QString mbid;
    QString title;
    QString type;
    QString date;
    qint64 totalListenCount = 0;
};

struct LbArtistTags {
    QString mbid;
    QStringList tags;
};

class ListenBrainzClient : public QObject {
    Q_OBJECT
public:
    using SimilarArtistsCallback = std::function<void(
        const QList<LbSimilarArtist>& artists, const QString& error)>;
    using TopRecordingsCallback = std::function<void(
        const QList<LbTopRecording>& recordings, const QString& error)>;
    using TopReleaseGroupsCallback = std::function<void(
        const QList<LbReleaseGroup>& releaseGroups, const QString& error)>;
    using ArtistTagsCallback = std::function<void(
        const QList<LbArtistTags>& tags, const QString& error)>;

    ListenBrainzClient(IHttpClient* http, RateLimiter* limiter, ApiCache* cache,
                       QObject* parent = nullptr);
    ~ListenBrainzClient() override;

    void setBaseUrl(const QUrl& base);
    QUrl baseUrl() const;

    void setToken(const QString& token);
    QString token() const;

    void similarViaLbRadio(const QString& seedArtistMbid,
                           SimilarArtistsCallback done,
                           const QString& mode = QStringLiteral("easy"),
                           int maxSimilarArtists = 5,
                           int maxRecordingsPerArtist = 3,
                           int popBegin = 0,
                           int popEnd = 100);
    void topRecordingsForArtist(const QString& artistMbid,
                                TopRecordingsCallback done);
    void topReleaseGroupsForArtist(const QString& artistMbid,
                                   TopReleaseGroupsCallback done);
    void artistTags(const QStringList& artistMbids, ArtistTagsCallback done);

    // Отменяет текущий HTTP-запрос; колбэки отменённой операции не вызываются.
    void cancel();

    // --- Чистые функции построения URL и разбора JSON (тестируются без сети) ---
    static QUrl similarViaLbRadioUrl(const QUrl& base,
                                     const QString& seedArtistMbid,
                                     const QString& mode = QStringLiteral("easy"),
                                     int maxSimilarArtists = 5,
                                     int maxRecordingsPerArtist = 3,
                                     int popBegin = 0,
                                     int popEnd = 100);
    static QUrl topRecordingsUrl(const QUrl& base, const QString& artistMbid);
    static QUrl topReleaseGroupsUrl(const QUrl& base, const QString& artistMbid);
    static QUrl artistTagsUrl(const QUrl& base, const QStringList& artistMbids);

    static QList<LbSimilarArtist> parseLbRadioSimilar(
        const QByteArray& body, const QString& seedArtistMbid,
        bool* ok = nullptr);
    static QList<LbTopRecording> parseTopRecordings(const QByteArray& body,
                                                    bool* ok = nullptr);
    static QList<LbReleaseGroup> parseTopReleaseGroups(const QByteArray& body,
                                                       bool* ok = nullptr);
    static QList<LbArtistTags> parseArtistTags(const QByteArray& body,
                                               bool* ok = nullptr);

private:
    void request(const QUrl& url, int ttlDays,
                 std::function<void(const HttpResult&)> done);
    void handleResult(const QUrl& url, int ttlDays, quint64 generation,
                      const std::function<void(const HttpResult&)>& done,
                      const HttpResult& result);

    bool isNotFoundPayload(const QByteArray& payload) const;
    QHash<QString, QString> requestHeaders() const;

    IHttpClient* http_ = nullptr;
    RateLimiter* limiter_ = nullptr;
    ApiCache* cache_ = nullptr;
    QUrl baseUrl_ = QUrl(QStringLiteral("https://api.listenbrainz.org"));
    QString token_;
    quint64 generation_ = 0;
};
