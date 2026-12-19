#include "library/Track.hpp"
#include "stats/ListeningStats.hpp"
#include "stats/StatsDatabase.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

namespace {

Track makeTrack(const QString& path, const QString& artist, const QString& title,
                const QString& album = QString(), qint64 durationMs = 180'000,
                const QString& genre = QString()) {
    Track track;
    track.path = pathFromDb(path);
    track.artist = artist;
    track.title = title;
    track.album = album;
    track.genre = genre;
    track.durationMs = durationMs;
    return track;
}

QString dbPath(const QTemporaryDir& dir, const QString& name = QStringLiteral("stats.db")) {
    return dir.filePath(name);
}

// Количество строк в таблице кэша. Открывается отдельным соединением после
// закрытия ListeningStats, чтобы не проверять кэши через приватный API.
int rowCount(const QString& dbFile, const QString& table) {
    StatsDatabase database(pathFromDb(dbFile));
    QString error;
    if (!database.open(&error) || !database.migrate(&error)) return -1;
    QSqlQuery query(database.db());
    if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(table)) ||
        !query.next()) {
        return -1;
    }
    return query.value(0).toInt();
}

}  // namespace

class TestListeningStats : public QObject {
    Q_OBJECT

private slots:
    void emptyDatabase();
    void recordsEventsAndEmitsSignal();
    void partialPlayIsUpdatedInPlace();
    void artistsSortedByTotalTime();
    void tracksSortedByPlayCount();
    void recentlyPlayedByLastTime();
    void periodFiltering();
    void playCountForPath();
    void negativeListenedClamped();
    void emptyPathIgnored();
    void persistenceAcrossReopen();
    void saveLoadRoundTrip();
    void loadIsIdempotent();
    void completionRateCountsFinishedPlays();
    void topTagsAggregatesListeningTime();
    void clearHistoryKeepsCaches();
    void pruneOlderThanRemovesOldEvents();
    void vacuumSucceeds();
};

void TestListeningStats::emptyDatabase() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    QVERIFY(stats.topArtists(ListeningStats::Period::AllTime, 10).isEmpty());
    QVERIFY(stats.topTracks(ListeningStats::Period::AllTime, 10).isEmpty());
    QVERIFY(stats.recentlyPlayed(ListeningStats::Period::AllTime, 10).isEmpty());
    QCOMPARE(stats.playCountFor(pathFromDb("/music/nothing.mp3")), 0);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(0));
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 0);
    QCOMPARE(stats.completionRate(pathFromDb("/music/nothing.mp3"),
                                  ListeningStats::Period::AllTime),
             0.0);
    QVERIFY(stats.topTags(ListeningStats::Period::AllTime, 10).isEmpty());

    // Очистка/обслуживание пустой БД не считается ошибкой.
    QVERIFY(stats.clearHistory());
    QVERIFY(stats.pruneOlderThan(7));
    QVERIFY(stats.vacuum());

    // n == 0 — пустой список, отрицательный n — без ограничения.
    QVERIFY(stats.topArtists(ListeningStats::Period::AllTime, 0).isEmpty());
    QVERIFY(stats.topArtists(ListeningStats::Period::AllTime, -1).isEmpty());
}

void TestListeningStats::recordsEventsAndEmitsSignal() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    QSignalSpy spy(&stats, &ListeningStats::statsChanged);
    stats.recordPlay(makeTrack(QStringLiteral("/music/a.mp3"),
                               QStringLiteral("Alpha"), QStringLiteral("One")),
                     42'000);

    QCOMPARE(spy.count(), 1);
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(42'000));
}

void TestListeningStats::partialPlayIsUpdatedInPlace() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    const Track track = makeTrack(QStringLiteral("/music/partial.mp3"),
                                  QStringLiteral("Artist"), QStringLiteral("Partial"));
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 id = stats.insertPlay(track, 10'000, now);
    QVERIFY(id > 0);
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(10'000));

    QSignalSpy spy(&stats, &ListeningStats::statsChanged);
    QVERIFY(stats.updatePlay(id, track, 170'000));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(170'000));
    const auto tracks = stats.topTracks(ListeningStats::Period::AllTime, 10);
    QCOMPARE(tracks.size(), 1);
    QCOMPARE(tracks.at(0).completedCount, 1);

    QVERIFY(stats.removePlay(id));
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 0);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(0));
}

void TestListeningStats::artistsSortedByTotalTime() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    stats.recordPlay(makeTrack(QStringLiteral("/music/a1.mp3"),
                               QStringLiteral("Alpha"), QStringLiteral("A1")),
                     100'000, now - 3'000);
    stats.recordPlay(makeTrack(QStringLiteral("/music/a2.mp3"),
                               QStringLiteral("Alpha"), QStringLiteral("A2")),
                     50'000, now - 2'000);
    stats.recordPlay(makeTrack(QStringLiteral("/music/b1.mp3"),
                               QStringLiteral("Beta"), QStringLiteral("B1")),
                     200'000, now - 1'000);

    const auto artists = stats.topArtists(ListeningStats::Period::AllTime, 10);
    QCOMPARE(artists.size(), 2);
    QCOMPARE(artists.at(0).artist, QStringLiteral("Beta"));
    QCOMPARE(artists.at(0).totalMs, qint64(200'000));
    QCOMPARE(artists.at(1).artist, QStringLiteral("Alpha"));
    QCOMPARE(artists.at(1).totalMs, qint64(150'000));
    QCOMPARE(artists.at(1).playCount, 2);
}

void TestListeningStats::tracksSortedByPlayCount() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    stats.recordPlay(makeTrack(QStringLiteral("/music/frequent.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("Frequent")),
                     10'000, now - 3'000);
    stats.recordPlay(makeTrack(QStringLiteral("/music/frequent.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("Frequent")),
                     10'000, now - 2'000);
    stats.recordPlay(makeTrack(QStringLiteral("/music/long.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("Long")),
                     120'000, now - 1'000);

    const auto tracks = stats.topTracks(ListeningStats::Period::AllTime, 10);
    QCOMPARE(tracks.size(), 2);
    QCOMPARE(tracks.at(0).path, pathFromDb("/music/frequent.mp3"));
    QCOMPARE(tracks.at(0).playCount, 2);
    QCOMPARE(tracks.at(1).path, pathFromDb("/music/long.mp3"));
}

void TestListeningStats::recentlyPlayedByLastTime() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    stats.recordPlay(makeTrack(QStringLiteral("/music/old.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("Old")),
                     30'000, now - 60'000);
    stats.recordPlay(makeTrack(QStringLiteral("/music/new.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("New")),
                     30'000, now - 1'000);

    const auto tracks = stats.recentlyPlayed(ListeningStats::Period::AllTime, 10);
    QCOMPARE(tracks.size(), 2);
    QCOMPARE(tracks.at(0).path, pathFromDb("/music/new.mp3"));
    QCOMPARE(tracks.at(1).path, pathFromDb("/music/old.mp3"));
}

void TestListeningStats::periodFiltering() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    stats.recordPlay(makeTrack(QStringLiteral("/music/old.mp3"),
                               QStringLiteral("Old Artist"), QStringLiteral("Old")),
                     60'000, now - 40LL * 24 * 60 * 60 * 1000);
    stats.recordPlay(makeTrack(QStringLiteral("/music/recent.mp3"),
                               QStringLiteral("Recent Artist"), QStringLiteral("Recent")),
                     45'000, now - 24LL * 60 * 60 * 1000);

    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 2);
    QCOMPARE(stats.totalPlays(ListeningStats::Period::Last30Days), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::Last7Days), qint64(45'000));

    const auto artists = stats.topArtists(ListeningStats::Period::Last30Days, 10);
    QCOMPARE(artists.size(), 1);
    QCOMPARE(artists.at(0).artist, QStringLiteral("Recent Artist"));
}

void TestListeningStats::playCountForPath() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    const Track track = makeTrack(QStringLiteral("/music/one.mp3"),
                                  QStringLiteral("Artist"), QStringLiteral("One"));
    stats.recordPlay(track, 30'000);
    stats.recordPlay(track, 30'000);
    stats.recordPlay(makeTrack(QStringLiteral("/music/two.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("Two")), 30'000);

    QCOMPARE(stats.playCountFor(track.path), 2);
    QCOMPARE(stats.playCountFor(pathFromDb("/music/two.mp3")), 1);
    QCOMPARE(stats.playCountFor(pathFromDb("/music/missing.mp3")), 0);
}

void TestListeningStats::negativeListenedClamped() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    stats.recordPlay(makeTrack(QStringLiteral("/music/a.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("One")),
                     -5'000);

    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(0));
}

void TestListeningStats::emptyPathIgnored() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    stats.recordPlay(Track{}, 30'000);
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 0);
}

void TestListeningStats::persistenceAcrossReopen() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dbPath(dir);

    {
        ListeningStats stats(pathFromDb(file));
        QVERIFY(stats.isReady());
        stats.recordPlay(makeTrack(QStringLiteral("/music/a.mp3"),
                                   QStringLiteral("Artist"), QStringLiteral("One")),
                         55'000);
    }

    {
        ListeningStats stats(pathFromDb(file));
        QVERIFY(stats.isReady());
        QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
        QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(55'000));
        QCOMPARE(stats.playCountFor(pathFromDb("/music/a.mp3")), 1);
    }
}

void TestListeningStats::saveLoadRoundTrip() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString exportFile = dir.filePath(QStringLiteral("stats.json"));
    {
        ListeningStats stats(pathFromDb(dbPath(dir, QStringLiteral("source.db"))));
        QVERIFY(stats.isReady());
        stats.recordPlay(makeTrack(QStringLiteral("/music/a.mp3"),
                                   QStringLiteral("Alpha"), QStringLiteral("One"),
                                   QStringLiteral("Album"), 100'000),
                         95'000);
        stats.recordPlay(makeTrack(QStringLiteral("/music/b.mp3"),
                                   QStringLiteral("Beta"), QStringLiteral("Two")),
                         20'000, 1'700'000'000'000LL);
        QVERIFY2(stats.save(pathFromDb(exportFile)), qPrintable(stats.lastError()));
    }

    QVERIFY(QFile::exists(exportFile));
    {
        ListeningStats stats(pathFromDb(dbPath(dir, QStringLiteral("target.db"))));
        QVERIFY(stats.isReady());
        QVERIFY2(stats.load(pathFromDb(exportFile)), qPrintable(stats.lastError()));

        QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 2);
        QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(115'000));
        QCOMPARE(stats.playCountFor(pathFromDb("/music/a.mp3")), 1);
        QCOMPARE(stats.playCountFor(pathFromDb("/music/b.mp3")), 1);

        const auto artists = stats.topArtists(ListeningStats::Period::AllTime, 10);
        QCOMPARE(artists.size(), 2);

        // completed сохраняется в JSON: 95 000 из 100 000 — это >= 90%.
        QFile file(exportFile);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
        const QJsonArray plays = document.object().value(QStringLiteral("plays")).toArray();
        QCOMPARE(plays.size(), 2);

        bool foundCompleted = false;
        for (const QJsonValue& value : plays) {
            const QJsonObject item = value.toObject();
            if (item.value(QStringLiteral("title")).toString() == QStringLiteral("One")) {
                foundCompleted = item.value(QStringLiteral("completed")).toBool();
            }
        }
        QVERIFY(foundCompleted);
    }
}

void TestListeningStats::loadIsIdempotent() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString exportFile = dir.filePath(QStringLiteral("stats.json"));

    {
        ListeningStats stats(pathFromDb(dbPath(dir, QStringLiteral("source.db"))));
        QVERIFY(stats.isReady());
        stats.recordPlay(makeTrack(QStringLiteral("/music/a.mp3"),
                                   QStringLiteral("Artist"), QStringLiteral("One")),
                         30'000);
        QVERIFY(stats.save(pathFromDb(exportFile)));
    }

    ListeningStats stats(pathFromDb(dbPath(dir, QStringLiteral("target.db"))));
    QVERIFY(stats.isReady());
    QVERIFY(stats.load(pathFromDb(exportFile)));
    QVERIFY(stats.load(pathFromDb(exportFile)));

    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(30'000));
}

void TestListeningStats::completionRateCountsFinishedPlays() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString path = QStringLiteral("/music/finished.mp3");
    const Track track = makeTrack(path, QStringLiteral("Artist"),
                                  QStringLiteral("Finished"),
                                  QStringLiteral("Album"), 100'000,
                                  QStringLiteral("Rock"));

    stats.recordPlay(track, 95'000, now - 3'000);   // completed
    stats.recordPlay(track, 90'000, now - 2'000);   // completed
    stats.recordPlay(track, 40'000, now - 1'000);   // не завершён
    stats.recordPlay(track, 95'000,
                     now - 40LL * 24 * 60 * 60 * 1000);  // старше 30 дней

    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 4);
    QVERIFY(qFuzzyCompare(
        stats.completionRate(pathFromDb(path), ListeningStats::Period::AllTime),
        3.0 / 4.0));
    QVERIFY(qFuzzyCompare(
        stats.completionRate(pathFromDb(path), ListeningStats::Period::Last30Days),
        2.0 / 3.0));

    QCOMPARE(stats.completionRate(pathFromDb("/music/missing.mp3"),
                                  ListeningStats::Period::AllTime),
             0.0);
}

void TestListeningStats::topTagsAggregatesListeningTime() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    stats.recordPlay(makeTrack(QStringLiteral("/music/a.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("A"),
                               QString(), 100'000, QStringLiteral("Rock")),
                     60'000);
    stats.recordPlay(makeTrack(QStringLiteral("/music/b.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("B"),
                               QString(), 100'000, QStringLiteral("Rock")),
                     40'000);
    stats.recordPlay(makeTrack(QStringLiteral("/music/c.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("C"),
                               QString(), 100'000, QStringLiteral("Jazz")),
                     30'000);

    const auto tags = stats.topTags(ListeningStats::Period::AllTime, 10);
    QCOMPARE(tags.size(), 2);
    QCOMPARE(tags.at(0).first, QStringLiteral("Rock"));
    QCOMPARE(tags.at(0).second, qint64(100'000));
    QCOMPARE(tags.at(1).first, QStringLiteral("Jazz"));
    QCOMPARE(tags.at(1).second, qint64(30'000));

    QCOMPARE(stats.topTags(ListeningStats::Period::AllTime, 1).size(), 1);
    QCOMPARE(stats.topTags(ListeningStats::Period::AllTime, -1).size(), 2);
    QVERIFY(stats.topTags(ListeningStats::Period::AllTime, 0).isEmpty());
}

void TestListeningStats::clearHistoryKeepsCaches() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dbPath(dir);

    {
        ListeningStats stats(pathFromDb(file));
        QVERIFY(stats.isReady());
        stats.recordPlay(makeTrack(QStringLiteral("/music/a.mp3"),
                                   QStringLiteral("Artist"), QStringLiteral("A"),
                                   QString(), 100'000, QStringLiteral("Rock")),
                         60'000);
        QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    }

    // Наполняем кэши отдельным соединением: clearHistory() их не трогает.
    {
        StatsDatabase database(pathFromDb(file));
        QString error;
        QVERIFY2(database.open(&error), qPrintable(error));
        QVERIFY2(database.migrate(&error), qPrintable(error));
        QSqlQuery query(database.db());
        QVERIFY2(query.exec(QStringLiteral(
                     "INSERT INTO api_cache(cache_key, provider, payload,"
                     " fetched_at_ms, expires_at_ms)"
                     " VALUES ('k', 'musicbrainz', '{}', 1, 2)")),
                 qPrintable(query.lastError().text()));
        QVERIFY2(query.exec(QStringLiteral(
                     "INSERT INTO lyrics_cache(cache_key, artist, title, provider,"
                     " status, fetched_at_ms, expires_at_ms)"
                     " VALUES ('l', 'Artist', 'A', 'lrclib', 'ok', 1, 2)")),
                 qPrintable(query.lastError().text()));
    }

    {
        ListeningStats stats(pathFromDb(file));
        QVERIFY(stats.isReady());

        QSignalSpy spy(&stats, &ListeningStats::statsChanged);
        QVERIFY(stats.clearHistory());
        QCOMPARE(spy.count(), 1);
        QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 0);
        QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(0));
        QVERIFY(stats.topTracks(ListeningStats::Period::AllTime, 10).isEmpty());
        QVERIFY(stats.topTags(ListeningStats::Period::AllTime, 10).isEmpty());
        QCOMPARE(stats.playCountFor(pathFromDb("/music/a.mp3")), 0);
    }

    QCOMPARE(rowCount(file, QStringLiteral("api_cache")), 1);
    QCOMPARE(rowCount(file, QStringLiteral("lyrics_cache")), 1);
    QCOMPARE(rowCount(file, QStringLiteral("track_tags")), 1);
}

void TestListeningStats::pruneOlderThanRemovesOldEvents() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString oldPath = QStringLiteral("/music/old.mp3");
    const QString newPath = QStringLiteral("/music/new.mp3");

    stats.recordPlay(makeTrack(oldPath, QStringLiteral("Artist"),
                               QStringLiteral("Old")),
                     10'000, now - 30LL * 24 * 60 * 60 * 1000);
    stats.recordPlay(makeTrack(newPath, QStringLiteral("Artist"),
                               QStringLiteral("New")),
                     20'000, now - 24LL * 60 * 60 * 1000);
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 2);

    QSignalSpy spy(&stats, &ListeningStats::statsChanged);
    QVERIFY(!stats.pruneOlderThan(0));  // защита от случайной полной очистки
    QCOMPARE(spy.count(), 0);

    QVERIFY(stats.pruneOlderThan(7));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.playCountFor(pathFromDb(oldPath)), 0);
    QCOMPARE(stats.playCountFor(pathFromDb(newPath)), 1);
}

void TestListeningStats::vacuumSucceeds() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dbPath(dir)));
    QVERIFY(stats.isReady());

    stats.recordPlay(makeTrack(QStringLiteral("/music/a.mp3"),
                               QStringLiteral("Artist"), QStringLiteral("A")),
                     30'000);
    QVERIFY2(stats.vacuum(), qPrintable(stats.lastError()));

    // VACUUM — обслуживание, данные остаются на месте.
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(30'000));
}

QTEST_GUILESS_MAIN(TestListeningStats)

#include "test_stats.moc"
