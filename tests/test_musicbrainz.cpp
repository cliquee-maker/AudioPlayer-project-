#include "api/MusicBrainzClient.hpp"
#include "api/ApiCache.hpp"
#include "stats/StatsDatabase.hpp"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

#include <functional>

namespace {

class FakeHttpClient : public IHttpClient {
public:
    struct Response {
        int status = 200;
        QByteArray body;
        QString error;
    };

    QList<QUrl> requests;
    QList<QHash<QString, QString>> headers;
    QList<Response> responses;
    bool deferCallbacks = false;
    std::function<void(const HttpResult&)> pending;
    int cancelCount = 0;

    void get(const QUrl& url, const QHash<QString, QString>& requestHeaders,
             std::function<void(const HttpResult&)> done) override {
        requests.append(url);
        headers.append(requestHeaders);

        Response response;
        if (!responses.isEmpty()) response = responses.takeFirst();

        HttpResult result;
        result.status = response.status;
        result.body = response.body;
        result.error = response.error;

        if (deferCallbacks) {
            pending = std::move(done);
        } else {
            done(result);
        }
    }

    void cancel() override {
        ++cancelCount;
        pending = nullptr;
    }

    void flush(int status, const QByteArray& body, const QString& error = {}) {
        auto callback = pending;
        pending = nullptr;
        HttpResult result;
        result.status = status;
        result.body = body;
        result.error = error;
        if (callback) callback(result);
    }
};

QByteArray artistsJson() {
    return QByteArrayLiteral(R"({
        "artists": [
            {"id": "mbid-low", "name": "Low Score", "score": 50, "type": "Group", "country": "US"},
            {"id": "mbid-best", "name": "Portishead", "score": 100, "type": "Group", "country": "GB"},
            {"id": "mbid-mid", "name": "Close", "score": 85, "type": "Person", "country": "FR"}
        ]
    })");
}

QByteArray artistInfoJson() {
    return QByteArrayLiteral(R"({
        "id": "mbid-best",
        "name": "Portishead",
        "genres": [{"name": "Trip Hop", "count": 3}, {"name": "trip hop"}],
        "tags": [{"name": "downtempo"}]
    })");
}

QByteArray artistInfoTagsOnlyJson() {
    return QByteArrayLiteral(R"({
        "id": "mbid-best",
        "name": "Portishead",
        "genres": [],
        "tags": [{"name": "Downtempo"}, {"name": "downtempo"}, {"name": "Bristol"}]
    })");
}

QByteArray recordingInfoJson() {
    return QByteArrayLiteral(R"({
        "id": "rec-1",
        "title": "Roads",
        "genres": [{"name": "Trip Hop"}],
        "tags": [{"name": "sad"}]
    })");
}

QByteArray releaseGroupsJson() {
    return QByteArrayLiteral(R"({
        "release-groups": [
            {"id": "rg-1", "title": "Dummy", "primary-type": "Album",
             "first-release-date": "1994-08-22",
             "genres": [{"name": "Trip Hop"}], "tags": [{"name": "classic"}]}
        ]
    })");
}

QByteArray recordingsSearchJson() {
    return QByteArrayLiteral(R"({
        "recordings": [
            {"id": "rec-low", "title": "Roads", "score": 40,
             "artist-credit": [{"name": "Cover Band"}]},
            {"id": "rec-best", "title": "Roads", "score": 95,
             "artist-credit": [{"name": "Portishead"}]}
        ]
    })");
}

}  // namespace

class TestMusicBrainz : public QObject {
    Q_OBJECT

private slots:
    void urlBuildersSetPathAndQuery();
    void normalizeTagListLowercasesAndDedupes();
    void parseArtistMatches();
    void artistInfoPrefersGenresThenFallsBackToTags();
    void parseArtistInfoExtractsTypeAndArtistRelations();
    void parseRecordingInfoAndMatches();
    void parseReleaseGroups();
    void searchArtistFiltersByMinScore();
    void searchArtistUsesRateLimiter();
    void artistInfoCachesPositiveResponse();
    void artistInfoCachesNotFoundForSevenDays();
    void networkErrorIsReported();
    void cancelSuppressesPendingCallback();
    void invalidInputDoesNotHitNetwork();
};

void TestMusicBrainz::urlBuildersSetPathAndQuery() {
    const QUrl base(QStringLiteral("https://musicbrainz.org/ws/2/"));

    const QUrl search =
        MusicBrainzClient::searchArtistUrl(base, QStringLiteral("Portishead"));
    QCOMPARE(search.path(), QStringLiteral("/ws/2/artist/"));
    const QUrlQuery searchQuery(search);
    QCOMPARE(searchQuery.queryItemValue(QStringLiteral("query"),
                                        QUrl::FullyDecoded),
             QStringLiteral("artist:\"Portishead\""));
    QCOMPARE(searchQuery.queryItemValue(QStringLiteral("fmt")), QStringLiteral("json"));
    QCOMPARE(searchQuery.queryItemValue(QStringLiteral("limit")), QStringLiteral("5"));

    const QUrl info = MusicBrainzClient::artistInfoUrl(base, QStringLiteral("abc"));
    QCOMPARE(info.path(), QStringLiteral("/ws/2/artist/abc"));
    QCOMPARE(QUrlQuery(info).queryItemValue(QStringLiteral("inc"),
                                            QUrl::FullyDecoded),
             QStringLiteral("genres+tags+url-rels+artist-rels"));

    const QUrl recording =
        MusicBrainzClient::recordingInfoUrl(base, QStringLiteral("rec"));
    QCOMPARE(recording.path(), QStringLiteral("/ws/2/recording/rec"));

    const QUrl groups =
        MusicBrainzClient::releaseGroupsUrl(base, QStringLiteral("artist"));
    QCOMPARE(groups.path(), QStringLiteral("/ws/2/release-group/"));
    const QUrlQuery groupQuery(groups);
    QCOMPARE(groupQuery.queryItemValue(QStringLiteral("artist")),
             QStringLiteral("artist"));
    QCOMPARE(groupQuery.queryItemValue(QStringLiteral("limit")), QStringLiteral("100"));

    const QUrl recSearch = MusicBrainzClient::searchRecordingUrl(
        base, QStringLiteral("Roads"), QStringLiteral("Portishead"));
    QCOMPARE(recSearch.path(), QStringLiteral("/ws/2/recording/"));
    QCOMPARE(QUrlQuery(recSearch).queryItemValue(QStringLiteral("query"),
                                                 QUrl::FullyDecoded),
             QStringLiteral("recording:\"Roads\" AND artist:\"Portishead\""));
}

void TestMusicBrainz::normalizeTagListLowercasesAndDedupes() {
    const QStringList normalized = MusicBrainzClient::normalizeTagList(
        {QStringLiteral(" Trip Hop "), QStringLiteral("trip hop"),
         QStringLiteral("DOWNTEMPO"), QString()});
    QCOMPARE(normalized, QStringList({QStringLiteral("trip hop"),
                                      QStringLiteral("downtempo")}));
}

void TestMusicBrainz::parseArtistMatches() {
    bool ok = false;
    const QList<MbArtistMatch> matches =
        MusicBrainzClient::parseArtistMatches(artistsJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(matches.size(), 3);
    QCOMPARE(matches.at(0).mbid, QStringLiteral("mbid-low"));
    QCOMPARE(matches.at(1).name, QStringLiteral("Portishead"));
    QCOMPARE(matches.at(1).score, 100);
    QCOMPARE(matches.at(1).type, QStringLiteral("Group"));
    QCOMPARE(matches.at(1).country, QStringLiteral("GB"));

    QVERIFY(!MusicBrainzClient::parseArtistMatches(QByteArrayLiteral("<html>")).size());
}

void TestMusicBrainz::artistInfoPrefersGenresThenFallsBackToTags() {
    const MbArtistInfo info =
        MusicBrainzClient::parseArtistInfo(artistInfoJson());
    QVERIFY(info.found);
    QCOMPARE(info.mbid, QStringLiteral("mbid-best"));
    QCOMPARE(info.genres, QStringList({QStringLiteral("trip hop")}));
    QCOMPARE(info.effectiveTags(), QStringList({QStringLiteral("trip hop")}));

    const MbArtistInfo tagsOnly =
        MusicBrainzClient::parseArtistInfo(artistInfoTagsOnlyJson());
    QVERIFY(tagsOnly.found);
    QVERIFY(tagsOnly.genres.isEmpty());
    QCOMPARE(tagsOnly.effectiveTags(),
             QStringList({QStringLiteral("downtempo"), QStringLiteral("bristol")}));

    const MbArtistInfo broken =
        MusicBrainzClient::parseArtistInfo(QByteArrayLiteral("not json"));
    QVERIFY(!broken.found);
    QVERIFY(!broken.error.isEmpty());
}

void TestMusicBrainz::parseArtistInfoExtractsTypeAndArtistRelations() {
    const QByteArray payload = QByteArrayLiteral(R"({
        "id": "band-1",
        "name": "Radiohead",
        "type": "Group",
        "genres": [{"name": "alternative rock"}],
        "relations": [
            {
                "type": "official homepage",
                "direction": "forward",
                "url": {"resource": "https://radiohead.com"}
            },
            {
                "type": "Member of Band",
                "direction": "Backward",
                "ended": false,
                "artist": {"id": "person-1", "name": "Thom Yorke", "type": "Person"}
            },
            {
                "type": "Subgroup",
                "direction": "Forward",
                "ended": true,
                "artist": {"id": "sub-1", "name": "Side Subgroup", "type": "Group"}
            }
        ]
    })");

    const MbArtistInfo info = MusicBrainzClient::parseArtistInfo(payload);
    QVERIFY(info.found);
    QCOMPARE(info.type, QStringLiteral("Group"));
    QCOMPARE(info.relations.size(), 2);

    QCOMPARE(info.relations.at(0).mbid, QStringLiteral("person-1"));
    QCOMPARE(info.relations.at(0).name, QStringLiteral("Thom Yorke"));
    QCOMPARE(info.relations.at(0).artistType, QStringLiteral("Person"));
    QCOMPARE(info.relations.at(0).type, QStringLiteral("member of band"));
    QCOMPARE(info.relations.at(0).direction, QStringLiteral("backward"));
    QCOMPARE(info.relations.at(0).ended, false);

    QCOMPARE(info.relations.at(1).mbid, QStringLiteral("sub-1"));
    QCOMPARE(info.relations.at(1).name, QStringLiteral("Side Subgroup"));
    QCOMPARE(info.relations.at(1).artistType, QStringLiteral("Group"));
    QCOMPARE(info.relations.at(1).type, QStringLiteral("subgroup"));
    QCOMPARE(info.relations.at(1).direction, QStringLiteral("forward"));
    QCOMPARE(info.relations.at(1).ended, true);
}

void TestMusicBrainz::parseRecordingInfoAndMatches() {
    const MbRecordingInfo info =
        MusicBrainzClient::parseRecordingInfo(recordingInfoJson());
    QVERIFY(info.found);
    QCOMPARE(info.title, QStringLiteral("Roads"));
    QCOMPARE(info.effectiveTags(), QStringList({QStringLiteral("trip hop")}));

    bool ok = false;
    const QList<MbRecordingMatch> matches =
        MusicBrainzClient::parseRecordingMatches(recordingsSearchJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(matches.size(), 2);
    QCOMPARE(matches.at(1).mbid, QStringLiteral("rec-best"));
    QCOMPARE(matches.at(1).artistCredit, QStringLiteral("Portishead"));
    QCOMPARE(matches.at(1).score, 95);
}

void TestMusicBrainz::parseReleaseGroups() {
    bool ok = false;
    const QList<MbReleaseGroup> groups =
        MusicBrainzClient::parseReleaseGroups(releaseGroupsJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(groups.size(), 1);
    QCOMPARE(groups.at(0).mbid, QStringLiteral("rg-1"));
    QCOMPARE(groups.at(0).title, QStringLiteral("Dummy"));
    QCOMPARE(groups.at(0).primaryType, QStringLiteral("Album"));
    QCOMPARE(groups.at(0).firstReleaseDate, QStringLiteral("1994-08-22"));
    QCOMPARE(groups.at(0).genres, QStringList({QStringLiteral("trip hop")}));
}

void TestMusicBrainz::searchArtistFiltersByMinScore() {
    FakeHttpClient http;
    http.responses = {FakeHttpClient::Response{200, artistsJson(), {}}};
    MusicBrainzClient client(&http, nullptr, nullptr);
    client.setMinScore(80);

    bool done = false;
    QList<MbArtistMatch> received;
    QString error;
    client.searchArtist(QStringLiteral("Portishead"),
                        [&done, &received, &error](const QList<MbArtistMatch>& matches,
                                                   const QString& message) {
                            received = matches;
                            error = message;
                            done = true;
                        });

    QVERIFY(done);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(received.size(), 2);
    QCOMPARE(received.at(0).mbid, QStringLiteral("mbid-best"));
    QCOMPARE(received.at(1).mbid, QStringLiteral("mbid-mid"));

    QCOMPARE(http.requests.size(), 1);
    QVERIFY(http.headers.at(0).value(QStringLiteral("User-Agent"))
                .contains(QStringLiteral("LocalAudioPlayer")));
}

void TestMusicBrainz::searchArtistUsesRateLimiter() {
    FakeHttpClient http;
    http.responses = {FakeHttpClient::Response{200, artistsJson(), {}}};
    RateLimiter limiter(0);
    MusicBrainzClient client(&http, &limiter, nullptr);

    bool done = false;
    client.searchArtist(QStringLiteral("Portishead"),
                        [&done](const QList<MbArtistMatch>&, const QString&) {
                            done = true;
                        });

    QVERIFY(!done);  // запрос поставлен в очередь, а не выполнен синхронно
    QCOMPARE(limiter.pending(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
    QCOMPARE(http.requests.size(), 1);
}

void TestMusicBrainz::artistInfoCachesPositiveResponse() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ApiCache cache(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(cache.isReady(), qPrintable(cache.lastError()));

    FakeHttpClient http;
    http.responses = {FakeHttpClient::Response{200, artistInfoJson(), {}}};
    MusicBrainzClient client(&http, nullptr, &cache);

    int calls = 0;
    MbArtistInfo first;
    client.artistInfo(QStringLiteral("mbid-best"),
                      [&calls, &first](const MbArtistInfo& info) {
                          ++calls;
                          first = info;
                      });
    QCOMPARE(calls, 1);
    QVERIFY(first.found);

    MbArtistInfo second;
    client.artistInfo(QStringLiteral("mbid-best"),
                      [&calls, &second](const MbArtistInfo& info) {
                          ++calls;
                          second = info;
                      });
    QCOMPARE(calls, 2);
    QVERIFY(second.found);
    QCOMPARE(http.requests.size(), 1);  // второй раз из кэша
}

void TestMusicBrainz::artistInfoCachesNotFoundForSevenDays() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ApiCache cache(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(cache.isReady(), qPrintable(cache.lastError()));

    FakeHttpClient http;
    http.responses = {FakeHttpClient::Response{404, QByteArrayLiteral("{}"), {}}};
    MusicBrainzClient client(&http, nullptr, &cache);

    int calls = 0;
    QString firstError;
    client.artistInfo(QStringLiteral("missing"),
                      [&calls, &firstError](const MbArtistInfo& info) {
                          ++calls;
                          firstError = info.error;
                      });
    QCOMPARE(calls, 1);
    QVERIFY(firstError.contains(QStringLiteral("не найден")));

    bool found = true;
    client.artistInfo(QStringLiteral("missing"),
                      [&found](const MbArtistInfo& info) {
                          found = info.found;
                      });
    QVERIFY(!found);
    QCOMPARE(http.requests.size(), 1);  // 404 закэширован
}

void TestMusicBrainz::networkErrorIsReported() {
    FakeHttpClient http;
    http.responses = {
        FakeHttpClient::Response{0, {}, QStringLiteral("timeout")}};
    MusicBrainzClient client(&http, nullptr, nullptr);

    bool done = false;
    QString error;
    client.releaseGroups(QStringLiteral("artist"),
                         [&done, &error](const QList<MbReleaseGroup>&,
                                         const QString& message) {
                             error = message;
                             done = true;
                         });
    QVERIFY(done);
    QCOMPARE(error, QStringLiteral("timeout"));
}

void TestMusicBrainz::cancelSuppressesPendingCallback() {
    FakeHttpClient http;
    http.deferCallbacks = true;
    http.responses = {FakeHttpClient::Response{200, artistInfoJson(), {}}};
    MusicBrainzClient client(&http, nullptr, nullptr);

    int calls = 0;
    client.artistInfo(QStringLiteral("mbid-best"),
                      [&calls](const MbArtistInfo&) { ++calls; });
    QVERIFY(http.pending != nullptr);

    client.cancel();
    QCOMPARE(http.cancelCount, 1);
    QVERIFY(http.pending == nullptr);

    http.flush(200, artistInfoJson());
    QCOMPARE(calls, 0);
}

void TestMusicBrainz::invalidInputDoesNotHitNetwork() {
    FakeHttpClient http;
    MusicBrainzClient client(&http, nullptr, nullptr);

    bool done = false;
    client.searchArtist(QString(), [&done](const QList<MbArtistMatch>&,
                                           const QString&) { done = true; });
    QVERIFY(done);
    QCOMPARE(http.requests.size(), 0);

    done = false;
    client.artistInfo(QString(), [&done](const MbArtistInfo&) { done = true; });
    QVERIFY(done);
    QCOMPARE(http.requests.size(), 0);
}

QTEST_GUILESS_MAIN(TestMusicBrainz)
#include "test_musicbrainz.moc"
