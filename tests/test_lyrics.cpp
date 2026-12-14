#include "lyrics/LrcParser.hpp"
#include "lyrics/LrclibClient.hpp"
#include "lyrics/LyricsCache.hpp"
#include "lyrics/LyricsService.hpp"
#include "lyrics/LyricsTypes.hpp"
#include "library/Track.hpp"
#include "stats/StatsDatabase.hpp"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

#include <optional>

namespace {

Track makeTrack(const QString& artist, const QString& title, qint64 durationMs,
                const QString& album = QString()) {
    Track track;
    track.artist = artist;
    track.title = title;
    track.album = album;
    track.durationMs = durationMs;
    track.path = pathFromDb(QStringLiteral("/music/%1 - %2.mp3").arg(artist, title));
    return track;
}

QString okBody() {
    return QStringLiteral(
        R"({"id": 42, "instrumental": false,)"
        R"( "plainLyrics": "Hello", "syncedLyrics": "[00:00.00] Hello"})");
}

}  // namespace

class TestLyrics : public QObject {
    Q_OBJECT

private slots:
    void cacheKeyNormalizesArtistAndTitle();
    void getUrlEncodesQueryAndDuration();
    void parseGetBodyVariants();
    void searchPicksClosestDurationAndArtist();
    void cacheStoresAndExpires();
    void serviceServesCacheWithoutNetwork();
    void serviceReportsOfflineWithoutCache();
    void serviceIgnoresStaleResponse();
    void clientFallsBackToSearchOn404();
    void clientRetries429();
    void clientReportsNetworkError();
    void integrationLrclibKnownTrack();
    void parseLrcStandardAndMultiTimestamps();
    void parseLrcHonorsOffsetAndSkipsInvalid();
    void activeLrcLineIndexBoundaries();
};

void TestLyrics::cacheKeyNormalizesArtistAndTitle() {
    const Track a = makeTrack(QStringLiteral("Portishead"), QStringLiteral("Roads"), 305'000);
    const Track b = makeTrack(QStringLiteral("  portishead "), QStringLiteral(" ROADS  "),
                              305'400);
    const Track c = makeTrack(QStringLiteral("Portishead"), QStringLiteral("Roads"), 306'000);

    QCOMPARE(lyricsCacheKey(a), lyricsCacheKey(b));
    QVERIFY(lyricsCacheKey(a) != lyricsCacheKey(c));
}

void TestLyrics::getUrlEncodesQueryAndDuration() {
    const Track track = makeTrack(QStringLiteral("Порт Айленд"),
                                  QStringLiteral("Ünicode #1"),
                                  305'500, QStringLiteral("Альбом & Co"));
    const QUrl url = LrclibClient::getUrl(QUrl(QStringLiteral("https://lrclib.net")),
                                         track);
    QCOMPARE(url.path(), QStringLiteral("/api/get"));

    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("artist_name"), QUrl::FullyDecoded),
             QStringLiteral("Порт Айленд"));
    QCOMPARE(query.queryItemValue(QStringLiteral("track_name"), QUrl::FullyDecoded),
             QStringLiteral("Ünicode #1"));
    QCOMPARE(query.queryItemValue(QStringLiteral("album_name"), QUrl::FullyDecoded),
             QStringLiteral("Альбом & Co"));
    QCOMPARE(query.queryItemValue(QStringLiteral("duration"), QUrl::FullyDecoded),
             QStringLiteral("306"));

    const Track noDuration = makeTrack(QStringLiteral("A"), QStringLiteral("B"), 0);
    const QUrlQuery noDurationQuery(
        LrclibClient::getUrl(QUrl(QStringLiteral("https://lrclib.net")), noDuration));
    QVERIFY(!noDurationQuery.hasQueryItem(QStringLiteral("duration")));
    QVERIFY(!noDurationQuery.hasQueryItem(QStringLiteral("album_name")));
}

void TestLyrics::parseGetBodyVariants() {
    const LyricsResult ok = LrclibClient::parseGetBody(200, okBody().toUtf8());
    QCOMPARE(static_cast<int>(ok.status), static_cast<int>(LyricsResult::Status::Ok));
    QCOMPARE(ok.plain, QStringLiteral("Hello"));
    QCOMPARE(ok.synced, QStringLiteral("[00:00.00] Hello"));
    QCOMPARE(ok.provider, QStringLiteral("lrclib"));
    QCOMPARE(ok.providerId, qint64(42));

    const LyricsResult instrumental = LrclibClient::parseGetBody(
        200, QByteArrayLiteral(R"({"id": 7, "instrumental": true})"));
    QCOMPARE(static_cast<int>(instrumental.status),
             static_cast<int>(LyricsResult::Status::Instrumental));

    const LyricsResult empty = LrclibClient::parseGetBody(
        200, QByteArrayLiteral(R"({"id": 8, "plainLyrics": "", "syncedLyrics": ""})"));
    QCOMPARE(static_cast<int>(empty.status),
             static_cast<int>(LyricsResult::Status::NotFound));

    const LyricsResult notFound = LrclibClient::parseGetBody(
        404, QByteArrayLiteral(R"({"message": "Not found"})"));
    QCOMPARE(static_cast<int>(notFound.status),
             static_cast<int>(LyricsResult::Status::NotFound));

    const LyricsResult serverError = LrclibClient::parseGetBody(503, QByteArray());
    QCOMPARE(static_cast<int>(serverError.status),
             static_cast<int>(LyricsResult::Status::Error));
    QVERIFY(!serverError.error.isEmpty());

    const LyricsResult garbage = LrclibClient::parseGetBody(200, QByteArrayLiteral("<html>"));
    QCOMPARE(static_cast<int>(garbage.status),
             static_cast<int>(LyricsResult::Status::Error));
}

void TestLyrics::searchPicksClosestDurationAndArtist() {
    const QByteArray body = QByteArrayLiteral(R"([
        {"id": 1, "artistName": "Other", "duration": 200, "plainLyrics": "a"},
        {"id": 2, "artistName": "Portishead", "duration": 305, "plainLyrics": "b"},
        {"id": 3, "artistName": "Portishead", "duration": 400, "plainLyrics": "c"}
    ])");
    const LyricsResult result = LrclibClient::parseSearchBody(
        body, makeTrack(QStringLiteral("Portishead"), QStringLiteral("Roads"), 305'000));

    QCOMPARE(static_cast<int>(result.status),
             static_cast<int>(LyricsResult::Status::Ok));
    QCOMPARE(result.providerId, qint64(2));
    QCOMPARE(result.plain, QStringLiteral("b"));

    const LyricsResult none = LrclibClient::parseSearchBody(
        QByteArrayLiteral(R"([{"id": 4, "artistName": "Other", "duration": 100}])"),
        makeTrack(QStringLiteral("Portishead"), QStringLiteral("Roads"), 305'000));
    QCOMPARE(static_cast<int>(none.status),
             static_cast<int>(LyricsResult::Status::NotFound));
}

void TestLyrics::cacheStoresAndExpires() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    LyricsCache cache(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(cache.isReady(), qPrintable(cache.lastError()));

    const Track track = makeTrack(QStringLiteral("Portishead"),
                                  QStringLiteral("Roads"), 305'000);
    const QString key = lyricsCacheKey(track);

    LyricsResult result;
    result.status = LyricsResult::Status::Ok;
    result.plain = QStringLiteral("Hello");
    result.synced = QStringLiteral("[00:00.00] Hello");
    result.provider = QStringLiteral("lrclib");
    result.providerId = 42;
    QVERIFY(cache.store(key, track, result));

    const std::optional<LyricsResult> found = cache.find(key);
    QVERIFY(found.has_value());
    QCOMPARE(static_cast<int>(found->status),
             static_cast<int>(LyricsResult::Status::Ok));
    QCOMPARE(found->plain, QStringLiteral("Hello"));
    QCOMPARE(found->providerId, qint64(42));

    // Ошибки не кэшируются.
    LyricsResult error;
    error.status = LyricsResult::Status::Error;
    error.error = QStringLiteral("boom");
    QVERIFY(!cache.store(lyricsCacheKey(makeTrack(QStringLiteral("E"),
                                                   QStringLiteral("F"), 1000)),
                         track, error));

    // TTL 0 — запись сразу просрочена.
    cache.setTtlDays(0, 0);
    QVERIFY(cache.store(key, track, result));
    QVERIFY(!cache.find(key).has_value());
    QCOMPARE(cache.removeExpired(), 1);
}

void TestLyrics::serviceServesCacheWithoutNetwork() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dbPath = dir.filePath(QStringLiteral("stats.db"));
    const Track track = makeTrack(QStringLiteral("Portishead"),
                                  QStringLiteral("Roads"), 305'000);

    {
        LyricsCache cache(pathFromDb(dbPath));
        QVERIFY2(cache.isReady(), qPrintable(cache.lastError()));
        LyricsResult result;
        result.status = LyricsResult::Status::Ok;
        result.plain = QStringLiteral("Cached text");
        result.provider = QStringLiteral("lrclib");
        QVERIFY(cache.store(lyricsCacheKey(track), track, result));
    }

    LyricsService service(pathFromDb(dbPath));
    service.setNetworkEnabled(false);

    bool ready = false;
    LyricsResult received;
    connect(&service, &LyricsService::lyricsReady, this,
            [&ready, &received](const std::filesystem::path&, const LyricsResult& result) {
                received = result;
                ready = true;
            });

    service.request(track);
    QTRY_VERIFY(ready);
    QCOMPARE(static_cast<int>(received.status),
             static_cast<int>(LyricsResult::Status::Ok));
    QCOMPARE(received.plain, QStringLiteral("Cached text"));
}

void TestLyrics::serviceReportsOfflineWithoutCache() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    LyricsService service(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    service.setNetworkEnabled(false);

    bool ready = false;
    LyricsResult received;
    connect(&service, &LyricsService::lyricsReady, this,
            [&ready, &received](const std::filesystem::path&, const LyricsResult& result) {
                received = result;
                ready = true;
            });

    service.request(makeTrack(QStringLiteral("A"), QStringLiteral("B"), 100'000));
    QTRY_VERIFY(ready);
    QCOMPARE(static_cast<int>(received.status),
             static_cast<int>(LyricsResult::Status::Error));
    QVERIFY(received.error.contains(QStringLiteral("Нет соединения")));
}

void TestLyrics::serviceIgnoresStaleResponse() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    LyricsService service(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));

    using Done = std::function<void(const HttpReply&)>;
    QList<Done> pending;
    service.client().setHttpHandler(
        [&pending](const QUrl&, int, Done done) { pending.append(done); });

    int readyCount = 0;
    LyricsResult lastResult;
    std::filesystem::path lastPath;
    connect(&service, &LyricsService::lyricsReady, this,
            [&readyCount, &lastResult, &lastPath](
                const std::filesystem::path& path, const LyricsResult& result) {
                ++readyCount;
                lastResult = result;
                lastPath = path;
            });

    const Track first = makeTrack(QStringLiteral("Artist A"),
                                  QStringLiteral("Song A"), 180'000);
    const Track second = makeTrack(QStringLiteral("Artist B"),
                                   QStringLiteral("Song B"), 180'000);

    service.request(first);
    QCOMPARE(pending.size(), 1);

    // Переключение до ответа: старый запрос отменяется.
    service.request(second);
    QCOMPARE(pending.size(), 2);

    HttpReply firstReply;
    firstReply.status = 200;
    firstReply.body = QByteArrayLiteral(R"({"id": 1, "plainLyrics": "text A"})");
    pending.at(0)(firstReply);  // поколение не совпало — ответ игнорируется
    QCOMPARE(readyCount, 0);

    HttpReply secondReply;
    secondReply.status = 200;
    secondReply.body = QByteArrayLiteral(R"({"id": 2, "plainLyrics": "text B"})");
    pending.at(1)(secondReply);
    QCOMPARE(readyCount, 1);
    QCOMPARE(lastResult.plain, QStringLiteral("text B"));
    QVERIFY(lastPath == second.path);
}

void TestLyrics::clientFallsBackToSearchOn404() {
    LrclibClient client;
    int getCalls = 0;
    int searchCalls = 0;
    client.setHttpHandler([&getCalls, &searchCalls](
                              const QUrl& url, int,
                              std::function<void(const HttpReply&)> done) {
        HttpReply reply;
        if (url.path() == QStringLiteral("/api/get")) {
            ++getCalls;
            reply.status = 404;
        } else {
            ++searchCalls;
            reply.status = 200;
            reply.body = QByteArrayLiteral(
                R"([{"id": 5, "artistName": "Portishead",)"
                R"( "duration": 305, "plainLyrics": "found"}])");
        }
        done(reply);
    });

    bool received = false;
    LyricsResult result;
    connect(&client, &LrclibClient::finished, this,
            [&received, &result](const QString&, const LyricsResult& value) {
                result = value;
                received = true;
            });

    client.request(makeTrack(QStringLiteral("Portishead"),
                             QStringLiteral("Roads"), 305'000));
    QTRY_VERIFY(received);
    QCOMPARE(getCalls, 1);
    QCOMPARE(searchCalls, 1);
    QCOMPARE(static_cast<int>(result.status),
             static_cast<int>(LyricsResult::Status::Ok));
    QCOMPARE(result.plain, QStringLiteral("found"));
}

void TestLyrics::clientRetries429() {
    LrclibClient client;
    client.setRetryPolicy(2, 0);
    int attempts = 0;
    client.setHttpHandler([&attempts](const QUrl&, int,
                                      std::function<void(const HttpReply&)> done) {
        ++attempts;
        HttpReply reply;
        if (attempts == 1) {
            reply.status = 429;
            reply.retryAfterMs = 0;
        } else {
            reply.status = 200;
            reply.body = QByteArrayLiteral(
                R"({"id": 9, "plainLyrics": "after retry"})");
        }
        done(reply);
    });

    bool received = false;
    LyricsResult result;
    connect(&client, &LrclibClient::finished, this,
            [&received, &result](const QString&, const LyricsResult& value) {
                result = value;
                received = true;
            });

    client.request(makeTrack(QStringLiteral("A"), QStringLiteral("B"), 180'000));
    QTRY_VERIFY(received);
    QCOMPARE(attempts, 2);
    QCOMPARE(static_cast<int>(result.status),
             static_cast<int>(LyricsResult::Status::Ok));
    QCOMPARE(result.plain, QStringLiteral("after retry"));
}

void TestLyrics::clientReportsNetworkError() {
    LrclibClient client;
    client.setHttpHandler([](const QUrl&, int,
                             std::function<void(const HttpReply&)> done) {
        HttpReply reply;
        reply.error = QStringLiteral("timeout");
        done(reply);
    });

    bool received = false;
    LyricsResult result;
    connect(&client, &LrclibClient::finished, this,
            [&received, &result](const QString&, const LyricsResult& value) {
                result = value;
                received = true;
            });

    client.request(makeTrack(QStringLiteral("A"), QStringLiteral("B"), 180'000));
    QTRY_VERIFY(received);
    QCOMPARE(static_cast<int>(result.status),
             static_cast<int>(LyricsResult::Status::Error));
    QCOMPARE(result.error, QStringLiteral("timeout"));
}

void TestLyrics::integrationLrclibKnownTrack() {
    if (qEnvironmentVariableIsEmpty("AUDIOPLAYER_NETWORK_TESTS")) {
        QSKIP("Задайте AUDIOPLAYER_NETWORK_TESTS=1 для реального запроса к LRCLIB");
    }

    LrclibClient client;
    bool received = false;
    LyricsResult result;
    connect(&client, &LrclibClient::finished, this,
            [&received, &result](const QString&, const LyricsResult& value) {
                result = value;
                received = true;
            });

    client.request(makeTrack(QStringLiteral("Portishead"),
                             QStringLiteral("Roads"), 306'000));
    QTRY_VERIFY_WITH_TIMEOUT(received, 20000);
    QCOMPARE(static_cast<int>(result.status),
             static_cast<int>(LyricsResult::Status::Ok));
    QVERIFY(!result.plain.isEmpty() || !result.synced.isEmpty());
}

void TestLyrics::parseLrcStandardAndMultiTimestamps() {
    const QString raw = QStringLiteral(
        "[ar:Portishead]\n"
        "[ti:Roads]\n"
        "[00:20.00] Third\n"
        "[00:05.5] First\n"
        "[00:12.345][01:02] Chorus\n");

    const QVector<LrcLine> lines = parseLrc(raw);
    QCOMPARE(lines.size(), 4);
    QCOMPARE(lines[0].timeMs, qint64(5500));
    QCOMPARE(lines[0].text, QStringLiteral("First"));
    QCOMPARE(lines[1].timeMs, qint64(12345));
    QCOMPARE(lines[1].text, QStringLiteral("Chorus"));
    QCOMPARE(lines[2].timeMs, qint64(20000));
    QCOMPARE(lines[2].text, QStringLiteral("Third"));
    QCOMPARE(lines[3].timeMs, qint64(62000));
    QCOMPARE(lines[3].text, QStringLiteral("Chorus"));
}

void TestLyrics::parseLrcHonorsOffsetAndSkipsInvalid() {
    const QString raw = QStringLiteral(
        "[offset:500]\n"
        "[00:00.20] Clamped to zero\n"
        "[00:02.00] Shifted\n"
        "[00:75.00] Invalid seconds\n"
        "No timestamp here\n"
        "[00:04.00]   \n");

    const QVector<LrcLine> lines = parseLrc(raw);
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines[0].timeMs, qint64(0));
    QCOMPARE(lines[0].text, QStringLiteral("Clamped to zero"));
    QCOMPARE(lines[1].timeMs, qint64(1500));
    QCOMPARE(lines[1].text, QStringLiteral("Shifted"));
}

void TestLyrics::activeLrcLineIndexBoundaries() {
    const QVector<LrcLine> empty;
    QCOMPARE(activeLrcLineIndex(empty, 0), -1);

    const QVector<LrcLine> lines = {
        {5000, QStringLiteral("A")},
        {12500, QStringLiteral("B")},
        {20000, QStringLiteral("C")},
    };
    QCOMPARE(activeLrcLineIndex(lines, 0), -1);
    QCOMPARE(activeLrcLineIndex(lines, 4999), -1);
    QCOMPARE(activeLrcLineIndex(lines, 5000), 0);
    QCOMPARE(activeLrcLineIndex(lines, 12499), 0);
    QCOMPARE(activeLrcLineIndex(lines, 12500), 1);
    QCOMPARE(activeLrcLineIndex(lines, 19999), 1);
    QCOMPARE(activeLrcLineIndex(lines, 20000), 2);
    QCOMPARE(activeLrcLineIndex(lines, 99999), 2);
}

QTEST_GUILESS_MAIN(TestLyrics)
#include "test_lyrics.moc"
