#pragma once

// ============================================================================
// MusicBrainzClient — клиент MusicBrainz WS/2 (блок D2).
//
// Запросы идут через IHttpClient (подменяется в тестах), проходят через
// RateLimiter (не чаще 1 запроса/с) и кэшируются в ApiCache на 30 дней.
// 404 кэшируется на 7 дней sentinel-записью, чтобы не долбить сервер.
//
// Все методы асинхронные: сеть не блокирует вызывающего. Колбэк получает
// результат и человекочитаемую ошибку (пустую при успехе).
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

struct MbArtistMatch {
    QString mbid;
    QString name;
    int score = 0;
    QString type;
    QString country;
};

struct MbArtistRelation {
    QString mbid;
    QString name;
    QString artistType;  // e.g. "Group", "Person"
    QString type;        // normalized lowercase: "member of band", "subgroup", "collaboration", "founder", "is person"
    QString direction;   // normalized lowercase: "forward" or "backward"
    bool ended = false;
};

struct MbArtistInfo {
    QString mbid;
    QString name;
    QString type;
    QStringList genres;  // канонические жанры в нижнем регистре
    QStringList tags;    // fallback, если genres пуст
    QList<MbArtistRelation> relations;
    bool found = false;
    QString error;

    QStringList effectiveTags() const {
        return genres.isEmpty() ? tags : genres;
    }
};

struct MbRecordingMatch {
    QString mbid;
    QString title;
    QString artistCredit;
    int score = 0;
};

struct MbRecordingInfo {
    QString mbid;
    QString title;
    QStringList genres;
    QStringList tags;
    bool found = false;
    QString error;

    QStringList effectiveTags() const {
        return genres.isEmpty() ? tags : genres;
    }
};

struct MbReleaseGroup {
    QString mbid;
    QString title;
    QString primaryType;
    QString firstReleaseDate;
    QStringList genres;
    QStringList tags;
};

class MusicBrainzClient : public QObject {
    Q_OBJECT
public:
    using ArtistMatchesCallback = std::function<void(
        const QList<MbArtistMatch>& matches, const QString& error)>;
    using ArtistInfoCallback = std::function<void(const MbArtistInfo& info)>;
    using RecordingMatchesCallback = std::function<void(
        const QList<MbRecordingMatch>& matches, const QString& error)>;
    using RecordingInfoCallback = std::function<void(const MbRecordingInfo& info)>;
    using ReleaseGroupsCallback = std::function<void(
        const QList<MbReleaseGroup>& groups, const QString& error)>;

    MusicBrainzClient(IHttpClient* http, RateLimiter* limiter, ApiCache* cache,
                      QObject* parent = nullptr);
    ~MusicBrainzClient() override;

    // Порог совпадения score (по умолчанию 80). Ниже порога — не совпадение.
    void setMinScore(int score);
    int minScore() const;

    // Для тестов/прокси: по умолчанию https://musicbrainz.org/ws/2/
    void setBaseUrl(const QUrl& base);
    QUrl baseUrl() const;

    void searchArtist(const QString& name, ArtistMatchesCallback done);
    void artistInfo(const QString& mbid, ArtistInfoCallback done);
    void recordingInfo(const QString& mbid, RecordingInfoCallback done);
    void releaseGroups(const QString& artistMbid, ReleaseGroupsCallback done);
    void searchRecording(const QString& title, const QString& artist,
                         RecordingMatchesCallback done);

    // Отменяет текущий HTTP-запрос; колбэки отменённой операции не вызываются.
    void cancel();

    // --- Чистые функции разбора JSON (тестируются без сети) ---
    static QList<MbArtistMatch> parseArtistMatches(const QByteArray& body,
                                                   bool* ok = nullptr);
    static MbArtistInfo parseArtistInfo(const QByteArray& body);
    static MbRecordingInfo parseRecordingInfo(const QByteArray& body);
    static QList<MbRecordingMatch> parseRecordingMatches(const QByteArray& body,
                                                         bool* ok = nullptr);
    static QList<MbReleaseGroup> parseReleaseGroups(const QByteArray& body,
                                                    bool* ok = nullptr);
    static QStringList normalizeTagList(const QStringList& values);

    static QUrl searchArtistUrl(const QUrl& base, const QString& name,
                                int limit = 5);
    static QUrl artistInfoUrl(const QUrl& base, const QString& mbid);
    static QUrl recordingInfoUrl(const QUrl& base, const QString& mbid);
    static QUrl releaseGroupsUrl(const QUrl& base, const QString& artistMbid,
                                 int limit = 100);
    static QUrl searchRecordingUrl(const QUrl& base, const QString& title,
                                   const QString& artist, int limit = 5);

private:
    // Одновременно выполняется один запрос: новый отменяет предыдущий.
    void request(const QUrl& url, int ttlDays,
                 std::function<void(const HttpResult&)> done);
    void handleResult(const QUrl& url, int ttlDays, quint64 generation,
                      const std::function<void(const HttpResult&)>& done,
                      const HttpResult& result);

    bool isNotFoundPayload(const QByteArray& payload) const;

    IHttpClient* http_ = nullptr;
    RateLimiter* limiter_ = nullptr;
    ApiCache* cache_ = nullptr;
    QUrl baseUrl_ = QUrl(QStringLiteral("https://musicbrainz.org/ws/2/"));
    int minScore_ = 80;
    quint64 generation_ = 0;
};
