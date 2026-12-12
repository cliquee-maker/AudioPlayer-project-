#include "api/ApiCache.hpp"
#include "api/ExternalDiscoveryService.hpp"
#include "api/ListenBrainzClient.hpp"
#include "api/MusicBrainzClient.hpp"
#include "stats/StatsDatabase.hpp"

#include <QHash>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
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

    using Handler = std::function<Response(const QUrl&)>;

    QList<QUrl> requests;
    QList<QHash<QString, QString>> headers;
    QList<Response> responses;
    Handler handler;
    bool deferCallbacks = false;
    std::function<void(const HttpResult&)> pending;
    int cancelCount = 0;

    void get(const QUrl& url, const QHash<QString, QString>& requestHeaders,
             std::function<void(const HttpResult&)> done) override {
        requests.append(url);
        headers.append(requestHeaders);

        Response response;
        if (handler) {
            response = handler(url);
        } else if (!responses.isEmpty()) {
            response = responses.takeFirst();
        }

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

QByteArray lbRadioJson() {
    return QByteArrayLiteral(R"({
        "seed-mbid": [
            {"recording_mbid": "rec-seed", "similar_artist_mbid": "seed-mbid",
             "similar_artist_name": "Radiohead", "total_listen_count": 999999}
        ],
        "sim-low": [
            {"recording_mbid": "rec-l1", "similar_artist_mbid": "sim-low",
             "similar_artist_name": "Low Artist", "total_listen_count": 50}
        ],
        "sim-high": [
            {"recording_mbid": "rec-h1", "similar_artist_mbid": "sim-high",
             "similar_artist_name": "Massive Attack", "total_listen_count": 300},
            {"recording_mbid": "rec-h2", "similar_artist_mbid": "sim-high",
             "similar_artist_name": "Massive Attack", "total_listen_count": 200},
            {"recording_mbid": "rec-h1", "similar_artist_mbid": "sim-high",
             "similar_artist_name": "Massive Attack", "total_listen_count": 100}
        ]
    })");
}

QByteArray topRecordingsJson() {
    return QByteArrayLiteral(R"([
        {"recording_mbid": "r1", "recording_name": "Teardrop",
         "release_name": "Mezzanine", "release_mbid": "rel-1",
         "artist_name": "Massive Attack", "total_listen_count": 500},
        {"recording_mbid": "r2", "recording_name": "teardrop",
         "release_name": "Collected", "release_mbid": "rel-2",
         "artist_name": "Massive Attack", "total_listen_count": 100},
        {"recording_mbid": "r3", "recording_name": "Angel",
         "release_name": "Mezzanine", "release_mbid": "rel-1",
         "artist_name": "Massive Attack", "total_listen_count": 400}
    ])");
}

QByteArray topReleaseGroupsJson() {
    return QByteArrayLiteral(R"([
        {"release_group_mbid": "rg1", "total_listen_count": 900,
         "release_group": {"name": "Mezzanine", "type": "Album", "date": "1998-04-20"}},
        {"release_group_mbid": "rg2", "total_listen_count": 200,
         "release_group": {"name": "mezzanine", "type": "Album", "date": "1998-04-20"}},
        {"release_group_mbid": "rg3", "total_listen_count": 700,
         "release": {"name": "Blue Lines", "type": "Album", "date": "1991-04-08"}},
        {"release_group_mbid": "rg4", "release_group_name": "Protection",
         "type": "Album", "first_release_date": "1994-09-26", "total_listen_count": 500}
    ])");
}

QByteArray artistTagsJson() {
    return QByteArrayLiteral(R"({
        "artists": [
            {
                "artist_mbid": "sim-high",
                "tags": [{"tag": "Trip Hop", "count": 5}, {"tag": "trip hop", "count": 2}],
                "tag": {"artist": [{"tag": "Electronic"}]}
            }
        ]
    })");
}

}  // namespace

class TestListenBrainz : public QObject {
    Q_OBJECT

private slots:
    void urlBuildersSetPathAndQuery();
    void parseLbRadioExcludesSeedAndSortsByListens();
    void parseTopRecordingsAndReleaseGroupsDeduplicates();
    void handles204And404AndCachesResponses();
    void sendsAuthorizationHeaderWhenTokenSet();
    void usesRateLimiter();
    void cancelSuppressesPendingCallback();
    void discoveryServiceFetchesSimilarAlbumsTracksAndSideProjectsForBand();
    void discoveryServiceExtractsDirectSideProjectsForPerson();
    void discoveryServiceKeepsMusicBrainzWhenListenBrainzFails();
};

void TestListenBrainz::urlBuildersSetPathAndQuery() {
    const QUrl base(QStringLiteral("https://api.listenbrainz.org"));

    const QUrl radio = ListenBrainzClient::similarViaLbRadioUrl(
        base, QStringLiteral("seed-1"), QStringLiteral("MEDIUM"), 8, 4);
    QCOMPARE(radio.path(), QStringLiteral("/1/lb-radio/artist/seed-1"));
    const QUrlQuery radioQ(radio);
    QCOMPARE(radioQ.queryItemValue(QStringLiteral("mode")), QStringLiteral("medium"));
    QCOMPARE(radioQ.queryItemValue(QStringLiteral("max_similar_artists")),
             QStringLiteral("8"));
    QCOMPARE(radioQ.queryItemValue(QStringLiteral("max_recordings_per_artist")),
             QStringLiteral("4"));
    QCOMPARE(radioQ.queryItemValue(QStringLiteral("pop_begin")), QStringLiteral("0"));
    QCOMPARE(radioQ.queryItemValue(QStringLiteral("pop_end")), QStringLiteral("100"));

    const QUrl radioRange = ListenBrainzClient::similarViaLbRadioUrl(
        base, QStringLiteral("seed-1"), QStringLiteral("easy"), 5, 3, 20, 80);
    const QUrlQuery radioRangeQ(radioRange);
    QCOMPARE(radioRangeQ.queryItemValue(QStringLiteral("pop_begin")), QStringLiteral("20"));
    QCOMPARE(radioRangeQ.queryItemValue(QStringLiteral("pop_end")), QStringLiteral("80"));

    const QUrl recs =
        ListenBrainzClient::topRecordingsUrl(base, QStringLiteral("art-1"));
    QCOMPARE(recs.path(),
             QStringLiteral("/1/popularity/top-recordings-for-artist/art-1"));

    const QUrl rgs =
        ListenBrainzClient::topReleaseGroupsUrl(base, QStringLiteral("art-1"));
    QCOMPARE(rgs.path(),
             QStringLiteral("/1/popularity/top-release-groups-for-artist/art-1"));

    const QUrl tags = ListenBrainzClient::artistTagsUrl(
        base, {QStringLiteral("m1"), QStringLiteral("m2"), QStringLiteral("m1")});
    QCOMPARE(tags.path(), QStringLiteral("/1/metadata/artist/"));
    const QUrlQuery tagsQ(tags);
    QCOMPARE(tagsQ.queryItemValue(QStringLiteral("artist_mbids"),
                                   QUrl::FullyDecoded),
             QStringLiteral("m1,m2"));
    QCOMPARE(tagsQ.queryItemValue(QStringLiteral("inc")), QStringLiteral("tag"));
}

void TestListenBrainz::parseLbRadioExcludesSeedAndSortsByListens() {
    bool ok = false;
    const QList<LbSimilarArtist> parsed = ListenBrainzClient::parseLbRadioSimilar(
        lbRadioJson(), QStringLiteral("SEED-MBID"), &ok);
    QVERIFY(ok);
    QCOMPARE(parsed.size(), 2);
    QCOMPARE(parsed.at(0).mbid, QStringLiteral("sim-high"));
    QCOMPARE(parsed.at(0).name, QStringLiteral("Massive Attack"));
    QCOMPARE(parsed.at(0).totalListenCount, qint64(600));
    QCOMPARE(parsed.at(0).recordingMbids,
             QStringList({QStringLiteral("rec-h1"), QStringLiteral("rec-h2")}));
    QCOMPARE(parsed.at(1).mbid, QStringLiteral("sim-low"));
    QCOMPARE(parsed.at(1).totalListenCount, qint64(50));

    ok = false;
    const QList<LbSimilarArtist> empty = ListenBrainzClient::parseLbRadioSimilar(
        QByteArrayLiteral("{}"), QStringLiteral("seed"), &ok);
    QVERIFY(ok);
    QVERIFY(empty.isEmpty());

    ok = true;
    const QList<LbSimilarArtist> bad = ListenBrainzClient::parseLbRadioSimilar(
        QByteArrayLiteral("not json"), QStringLiteral("seed"), &ok);
    QVERIFY(!ok);
    QVERIFY(bad.isEmpty());
}

void TestListenBrainz::parseTopRecordingsAndReleaseGroupsDeduplicates() {
    bool ok = false;
    const QList<LbTopRecording> recs =
        ListenBrainzClient::parseTopRecordings(topRecordingsJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(recs.size(), 2);
    QCOMPARE(recs.at(0).title, QStringLiteral("Teardrop"));
    QCOMPARE(recs.at(0).releaseName, QStringLiteral("Mezzanine"));
    QCOMPARE(recs.at(0).totalListenCount, qint64(500));
    QCOMPARE(recs.at(1).title, QStringLiteral("Angel"));

    ok = false;
    const QList<LbReleaseGroup> rgs =
        ListenBrainzClient::parseTopReleaseGroups(topReleaseGroupsJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(rgs.size(), 3);
    QCOMPARE(rgs.at(0).title, QStringLiteral("Mezzanine"));
    QCOMPARE(rgs.at(0).type, QStringLiteral("Album"));
    QCOMPARE(rgs.at(0).date, QStringLiteral("1998-04-20"));
    QCOMPARE(rgs.at(1).title, QStringLiteral("Blue Lines"));
    QCOMPARE(rgs.at(2).title, QStringLiteral("Protection"));
    QCOMPARE(rgs.at(2).date, QStringLiteral("1994-09-26"));

    ok = false;
    const QList<LbArtistTags> tags =
        ListenBrainzClient::parseArtistTags(artistTagsJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(tags.size(), 1);
    QCOMPARE(tags.at(0).mbid, QStringLiteral("sim-high"));
    QCOMPARE(tags.at(0).tags,
             QStringList({QStringLiteral("trip hop"), QStringLiteral("electronic")}));
}

void TestListenBrainz::handles204And404AndCachesResponses() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ApiCache cache(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(cache.isReady(), qPrintable(cache.lastError()));

    FakeHttpClient http;
    http.responses = {
        FakeHttpClient::Response{204, {}, {}},
        FakeHttpClient::Response{404, QByteArrayLiteral("{}"), {}},
        FakeHttpClient::Response{200, lbRadioJson(), {}},
    };
    ListenBrainzClient client(&http, nullptr, &cache);

    // 204: empty result, no error, not cached as 200/404.
    QString err204 = QStringLiteral("unset");
    QList<LbSimilarArtist> list204;
    client.similarViaLbRadio(QStringLiteral("mbid-204"),
                             [&](const QList<LbSimilarArtist>& a, const QString& e) {
                                 list204 = a;
                                 err204 = e;
                             });
    QVERIFY(list204.isEmpty());
    QVERIFY(err204.isEmpty());

    // 404: error reported and cached as sentinel for 7 days.
    QString err404;
    client.similarViaLbRadio(QStringLiteral("mbid-404"),
                             [&](const QList<LbSimilarArtist>&, const QString& e) {
                                 err404 = e;
                             });
    QVERIFY(!err404.isEmpty());
    QCOMPARE(http.requests.size(), 2);

    err404.clear();
    client.similarViaLbRadio(QStringLiteral("mbid-404"),
                             [&](const QList<LbSimilarArtist>&, const QString& e) {
                                 err404 = e;
                             });
    QVERIFY(!err404.isEmpty());
    QCOMPARE(http.requests.size(), 2);  // cached

    // 200: cached in ApiCache.
    QList<LbSimilarArtist> first;
    client.similarViaLbRadio(QStringLiteral("seed-mbid"),
                             [&](const QList<LbSimilarArtist>& a, const QString&) {
                                 first = a;
                             });
    QCOMPARE(first.size(), 2);
    QCOMPARE(http.requests.size(), 3);

    QList<LbSimilarArtist> second;
    client.similarViaLbRadio(QStringLiteral("seed-mbid"),
                             [&](const QList<LbSimilarArtist>& a, const QString&) {
                                 second = a;
                             });
    QCOMPARE(second.size(), 2);
    QCOMPARE(http.requests.size(), 3);  // cached

    // 400: includes status code and server JSON error message.
    http.responses.append(FakeHttpClient::Response{
        400, QByteArrayLiteral(R"({"code":400,"error":"pop_begin must be specified"})"), {}});
    QString err400;
    client.similarViaLbRadio(QStringLiteral("seed-400"),
                             [&](const QList<LbSimilarArtist>&, const QString& e) {
                                 err400 = e;
                             });
    QVERIFY(err400.contains(QStringLiteral("400")));
    QVERIFY(err400.contains(QStringLiteral("pop_begin must be specified")));
}

void TestListenBrainz::sendsAuthorizationHeaderWhenTokenSet() {
    FakeHttpClient http;
    http.responses = {FakeHttpClient::Response{200, lbRadioJson(), {}}};
    ListenBrainzClient client(&http, nullptr, nullptr);
    client.setToken(QStringLiteral("secret-user-token"));

    bool done = false;
    client.similarViaLbRadio(QStringLiteral("seed-mbid"),
                             [&done](const QList<LbSimilarArtist>&, const QString&) {
                                 done = true;
                             });
    QVERIFY(done);
    QCOMPARE(http.headers.size(), 1);
    QCOMPARE(http.headers.at(0).value(QStringLiteral("Authorization")),
             QStringLiteral("Token secret-user-token"));
    QVERIFY(http.headers.at(0)
                .value(QStringLiteral("User-Agent"))
                .contains(QStringLiteral("LocalAudioPlayer")));
}

void TestListenBrainz::usesRateLimiter() {
    FakeHttpClient http;
    http.responses = {FakeHttpClient::Response{200, lbRadioJson(), {}}};
    RateLimiter limiter(0);
    ListenBrainzClient client(&http, &limiter, nullptr);

    bool done = false;
    client.similarViaLbRadio(QStringLiteral("seed-mbid"),
                             [&done](const QList<LbSimilarArtist>&, const QString&) {
                                 done = true;
                             });
    QVERIFY(!done);
    QCOMPARE(limiter.pending(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
    QCOMPARE(http.requests.size(), 1);
}

void TestListenBrainz::cancelSuppressesPendingCallback() {
    FakeHttpClient http;
    http.deferCallbacks = true;
    http.responses = {FakeHttpClient::Response{200, lbRadioJson(), {}}};
    ListenBrainzClient client(&http, nullptr, nullptr);

    int calls = 0;
    client.topRecordingsForArtist(QStringLiteral("sim-high"),
                                  [&calls](const QList<LbTopRecording>&, const QString&) {
                                      ++calls;
                                  });
    QVERIFY(http.pending != nullptr);

    client.cancel();
    QCOMPARE(http.cancelCount, 1);
    QVERIFY(http.pending == nullptr);

    http.flush(200, topRecordingsJson());
    QCOMPARE(calls, 0);
}

void TestListenBrainz::discoveryServiceFetchesSimilarAlbumsTracksAndSideProjectsForBand() {
    FakeHttpClient mbHttp;
    mbHttp.handler = [](const QUrl& url) -> FakeHttpClient::Response {
        const QString path = url.path();
        if (path == QStringLiteral("/ws/2/artist/")) {
            return {200, QByteArrayLiteral(R"({
                "artists": [{"id": "band-rh", "name": "Radiohead", "score": 100, "type": "Group", "country": "GB"}]
            })"), {}};
        }
        if (path == QStringLiteral("/ws/2/artist/band-rh")) {
            return {200, QByteArrayLiteral(R"({
                "id": "band-rh",
                "name": "Radiohead",
                "type": "Group",
                "genres": [{"name": "alternative rock"}],
                "relations": [
                    {"type": "subgroup", "direction": "forward",
                     "artist": {"id": "sub-1", "name": "Radiohead Strings", "type": "Group"}},
                    {"type": "member of band", "direction": "backward", "ended": false,
                     "artist": {"id": "mem-thom", "name": "Thom Yorke", "type": "Person"}},
                    {"type": "member of band", "direction": "backward", "ended": false,
                     "artist": {"id": "mem-jonny", "name": "Jonny Greenwood", "type": "Person"}}
                ]
            })"), {}};
        }
        if (path == QStringLiteral("/ws/2/release-group/")) {
            return {200, QByteArrayLiteral(R"({
                "release-groups": [
                    {"id": "rg-ok", "title": "OK Computer", "primary-type": "Album", "first-release-date": "1997-05-21"}
                ]
            })"), {}};
        }
        if (path == QStringLiteral("/ws/2/artist/mem-thom")) {
            return {200, QByteArrayLiteral(R"({
                "id": "mem-thom",
                "name": "Thom Yorke",
                "type": "Person",
                "relations": [
                    {"type": "member of band", "direction": "forward",
                     "artist": {"id": "band-rh", "name": "Radiohead", "type": "Group"}},
                    {"type": "member of band", "direction": "forward",
                     "artist": {"id": "sp-smile", "name": "The Smile", "type": "Group"}},
                    {"type": "member of band", "direction": "forward",
                     "artist": {"id": "sp-atoms", "name": "Atoms for Peace", "type": "Group"}}
                ]
            })"), {}};
        }
        if (path == QStringLiteral("/ws/2/artist/mem-jonny")) {
            return {200, QByteArrayLiteral(R"({
                "id": "mem-jonny",
                "name": "Jonny Greenwood",
                "type": "Person",
                "relations": [
                    {"type": "member of band", "direction": "forward",
                     "artist": {"id": "band-rh", "name": "Radiohead", "type": "Group"}},
                    {"type": "member of band", "direction": "forward",
                     "artist": {"id": "sp-smile", "name": "The Smile", "type": "Group"}}
                ]
            })"), {}};
        }
        return {404, QByteArrayLiteral("{}"), {}};
    };

    FakeHttpClient lbHttp;
    lbHttp.handler = [](const QUrl& url) -> FakeHttpClient::Response {
        const QString path = url.path();
        if (path == QStringLiteral("/1/lb-radio/artist/band-rh")) {
            return {200, QByteArrayLiteral(R"({
                "band-rh": [
                    {"recording_mbid": "r0", "similar_artist_mbid": "band-rh",
                     "similar_artist_name": "Radiohead", "total_listen_count": 9000}
                ],
                "sim-1": [
                    {"recording_mbid": "r1", "similar_artist_mbid": "sim-1",
                     "similar_artist_name": "Portishead", "total_listen_count": 500}
                ],
                "sim-2": [
                    {"recording_mbid": "r2", "similar_artist_mbid": "sim-2",
                     "similar_artist_name": "Bjork", "total_listen_count": 300}
                ]
            })"), {}};
        }
        if (path == QStringLiteral("/1/popularity/top-release-groups-for-artist/sim-1")) {
            return {200, QByteArrayLiteral(R"([
                {"release_group_mbid": "rg-d", "total_listen_count": 800,
                 "release_group": {"name": "Dummy", "type": "Album", "date": "1994-08-22"}}
            ])"), {}};
        }
        if (path == QStringLiteral("/1/popularity/top-recordings-for-artist/sim-1")) {
            return {200, QByteArrayLiteral(R"([
                {"recording_mbid": "rec-1", "recording_name": "Roads",
                 "release_name": "Dummy", "total_listen_count": 700}
            ])"), {}};
        }
        if (path == QStringLiteral("/1/popularity/top-release-groups-for-artist/sim-2")) {
            return {200, QByteArrayLiteral("[]"), {}};
        }
        if (path == QStringLiteral("/1/popularity/top-recordings-for-artist/sim-2")) {
            return {200, QByteArrayLiteral(R"([
                {"recording_mbid": "rec-2", "recording_name": "Joga",
                 "release_name": "Homogenic", "release_mbid": "rel-hom", "total_listen_count": 600}
            ])"), {}};
        }
        return {404, QByteArrayLiteral("{}"), {}};
    };

    MusicBrainzClient mb(&mbHttp, nullptr, nullptr);
    ListenBrainzClient lb(&lbHttp, nullptr, nullptr);
    ExternalDiscoveryService service(&mb, &lb);

    service.fetch(QStringLiteral("Radiohead"));

    const ArtistDiscoveryResult& res = service.result();
    QVERIFY(!res.loading);
    QVERIFY(res.seedFound);
    QCOMPARE(res.seedArtist.name, QStringLiteral("Radiohead"));
    QCOMPARE(res.genres, QStringList({QStringLiteral("alternative rock")}));
    QCOMPARE(res.releaseGroups.size(), 1);

    // Side-projects: subgroup + The Smile (merged via Thom Yorke, Jonny Greenwood) + Atoms for Peace.
    QCOMPARE(res.sideProjects.size(), 3);
    QCOMPARE(res.sideProjects.at(0).name, QStringLiteral("Radiohead Strings"));
    QCOMPARE(res.sideProjects.at(0).relation, QStringLiteral("subgroup"));
    QCOMPARE(res.sideProjects.at(1).name, QStringLiteral("The Smile"));
    QCOMPARE(res.sideProjects.at(1).viaMember,
             QStringLiteral("Thom Yorke, Jonny Greenwood"));
    QCOMPARE(res.sideProjects.at(2).name, QStringLiteral("Atoms for Peace"));
    QCOMPARE(res.sideProjects.at(2).viaMember, QStringLiteral("Thom Yorke"));

    // Similar artists: Portishead (albums + tracks) and Bjork (album synthesized from recording release_name).
    QCOMPARE(res.similarArtists.size(), 2);
    QCOMPARE(res.similarArtists.at(0).name, QStringLiteral("Portishead"));
    QVERIFY(res.similarArtists.at(0).detailsLoaded);
    QCOMPARE(res.similarArtists.at(0).albums.size(), 1);
    QCOMPARE(res.similarArtists.at(0).albums.at(0).title, QStringLiteral("Dummy"));
    QCOMPARE(res.similarArtists.at(0).tracks.size(), 1);
    QCOMPARE(res.similarArtists.at(0).tracks.at(0).title, QStringLiteral("Roads"));

    QCOMPARE(res.similarArtists.at(1).name, QStringLiteral("Bjork"));
    QVERIFY(res.similarArtists.at(1).detailsLoaded);
    QCOMPARE(res.similarArtists.at(1).albums.size(), 1);
    QCOMPARE(res.similarArtists.at(1).albums.at(0).title, QStringLiteral("Homogenic"));
    QCOMPARE(res.similarArtists.at(1).tracks.at(0).title, QStringLiteral("Joga"));

    const QStringList related = res.allRelatedArtistNames();
    QVERIFY(related.contains(QStringLiteral("Portishead")));
    QVERIFY(related.contains(QStringLiteral("The Smile")));
    QVERIFY(!related.contains(QStringLiteral("Radiohead")));
}

void TestListenBrainz::discoveryServiceExtractsDirectSideProjectsForPerson() {
    FakeHttpClient mbHttp;
    mbHttp.handler = [](const QUrl& url) -> FakeHttpClient::Response {
        const QString path = url.path();
        if (path == QStringLiteral("/ws/2/artist/")) {
            return {200, QByteArrayLiteral(R"({
                "artists": [{"id": "person-1", "name": "Thom Yorke", "score": 100, "type": "Person"}]
            })"), {}};
        }
        if (path == QStringLiteral("/ws/2/artist/person-1")) {
            return {200, QByteArrayLiteral(R"({
                "id": "person-1",
                "name": "Thom Yorke",
                "type": "Person",
                "relations": [
                    {"type": "member of band", "direction": "forward",
                     "artist": {"id": "band-rh", "name": "Radiohead", "type": "Group"}},
                    {"type": "member of band", "direction": "forward",
                     "artist": {"id": "sp-smile", "name": "The Smile", "type": "Group"}}
                ]
            })"), {}};
        }
        if (path == QStringLiteral("/ws/2/release-group/")) {
            return {200, QByteArrayLiteral(R"({"release-groups": []})"), {}};
        }
        return {404, QByteArrayLiteral("{}"), {}};
    };

    MusicBrainzClient mb(&mbHttp, nullptr, nullptr);
    ExternalDiscoveryService service(&mb, nullptr);

    service.fetch(QStringLiteral("Thom Yorke"));

    const ArtistDiscoveryResult& res = service.result();
    QVERIFY(!res.loading);
    QVERIFY(res.seedFound);
    QCOMPARE(mbHttp.requests.size(), 3);  // searchArtist + artistInfo + releaseGroups; 0 extra member lookups
    QCOMPARE(res.sideProjects.size(), 2);
    QCOMPARE(res.sideProjects.at(0).name, QStringLiteral("Radiohead"));
    QCOMPARE(res.sideProjects.at(0).relation, QStringLiteral("member"));
    QCOMPARE(res.sideProjects.at(1).name, QStringLiteral("The Smile"));
    QCOMPARE(res.sideProjects.at(1).relation, QStringLiteral("member"));
}

void TestListenBrainz::discoveryServiceKeepsMusicBrainzWhenListenBrainzFails() {
    FakeHttpClient mbHttp;
    mbHttp.handler = [](const QUrl& url) -> FakeHttpClient::Response {
        const QString path = url.path();
        if (path == QStringLiteral("/ws/2/artist/")) {
            return {200, QByteArrayLiteral(R"({
                "artists": [{"id": "mbid-1", "name": "Portishead", "score": 100, "type": "Group"}]
            })"), {}};
        }
        if (path == QStringLiteral("/ws/2/artist/mbid-1")) {
            return {200, QByteArrayLiteral(R"({
                "id": "mbid-1",
                "name": "Portishead",
                "type": "Group",
                "genres": [{"name": "trip hop"}],
                "relations": [
                    {"type": "subgroup", "direction": "forward",
                     "artist": {"id": "sub-1", "name": "Beak>", "type": "Group"}}
                ]
            })"), {}};
        }
        if (path == QStringLiteral("/ws/2/release-group/")) {
            return {200, QByteArrayLiteral(R"({
                "release-groups": [
                    {"id": "rg1", "title": "Dummy", "primary-type": "Album", "first-release-date": "1994-08-22"}
                ]
            })"), {}};
        }
        return {404, QByteArrayLiteral("{}"), {}};
    };

    FakeHttpClient lbHttp;
    lbHttp.responses = {
        FakeHttpClient::Response{0, {}, QStringLiteral("network timeout")}
    };

    MusicBrainzClient mb(&mbHttp, nullptr, nullptr);
    ListenBrainzClient lb(&lbHttp, nullptr, nullptr);
    ExternalDiscoveryService service(&mb, &lb);

    service.fetch(QStringLiteral("Portishead"));

    const ArtistDiscoveryResult& res = service.result();
    QVERIFY(!res.loading);
    QVERIFY(res.seedFound);
    QCOMPARE(res.genres, QStringList({QStringLiteral("trip hop")}));
    QCOMPARE(res.releaseGroups.size(), 1);
    QCOMPARE(res.sideProjects.size(), 1);
    QCOMPARE(res.sideProjects.at(0).name, QStringLiteral("Beak>"));
    QCOMPARE(res.similarError, QStringLiteral("network timeout"));
    QVERIFY(res.similarArtists.isEmpty());
}

QTEST_GUILESS_MAIN(TestListenBrainz)
#include "test_listenbrainz.moc"
