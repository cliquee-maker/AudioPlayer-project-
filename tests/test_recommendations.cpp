#include "db/Database.hpp"
#include "library/MusicLibrary.hpp"
#include "library/Track.hpp"
#include "recommend/RecommendationEngine.hpp"
#include "recommend/RecommendationService.hpp"
#include "stats/ListeningStats.hpp"
#include "stats/StatsDatabase.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <vector>

namespace {

QString createFile(const QTemporaryDir& dir, const QString& name) {
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return {};
    file.close();
    return path;
}

Track makeTrack(const QString& file, const QString& artist,
                const QString& album = QString(), const QString& genre = QString(),
                qint64 durationMs = 180'000) {
    Track track;
    track.path = pathFromDb(file);
    track.title = QFileInfo(file).completeBaseName();
    track.artist = artist;
    track.album = album;
    track.genre = genre;
    track.durationMs = durationMs;
    return track;
}

const RecommendationShelf* findShelf(const QList<RecommendationShelf>& shelves,
                                     const QString& id) {
    for (const RecommendationShelf& shelf : shelves) {
        if (shelf.id == id) return &shelf;
    }
    return nullptr;
}

bool containsPath(const RecommendationShelf& shelf, const std::filesystem::path& path) {
    return std::any_of(shelf.items.cbegin(), shelf.items.cend(),
                       [&path](const RecommendationItem& item) {
                           return item.track.path == path;
                       });
}

int countByArtist(const RecommendationShelf& shelf, const QString& artist) {
    return static_cast<int>(std::count_if(
        shelf.items.cbegin(), shelf.items.cend(),
        [&artist](const RecommendationItem& item) {
            return item.track.artist == artist;
        }));
}

qint64 nowMs() {
    return QDateTime::currentMSecsSinceEpoch();
}

}  // namespace

class TestRecommendations : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();

    void emptyLibraryProducesNoShelves();
    void newUserGetsNewShelf();
    void favoriteArtistAppearsInSimilarAndCurrentExcluded();
    void missingFilesExcluded();
    void diversificationLimitsArtist();
    void deterministicOrder();
    void genresShelfUsesTopTags();
    void serviceDebouncesStatsChanges();
};

void TestRecommendations::initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
}

void TestRecommendations::emptyLibraryProducesNoShelves() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    const std::vector<Track> tracks;
    RecommendationEngine engine(tracks, stats);
    QVERIFY(engine.build().isEmpty());
}

void TestRecommendations::newUserGetsNewShelf() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    std::vector<Track> tracks;
    for (int i = 0; i < 4; ++i) {
        const QString file = createFile(dir, QStringLiteral("track%1.mp3").arg(i));
        QVERIFY(!file.isEmpty());
        tracks.push_back(makeTrack(file, QStringLiteral("Artist %1").arg(i)));
    }

    RecommendationEngine engine(tracks, stats);
    const QList<RecommendationShelf> shelves = engine.build();

    const RecommendationShelf* fresh = findShelf(shelves, QStringLiteral("new"));
    QVERIFY(fresh != nullptr);
    QCOMPARE(fresh->items.size(), 4);
    for (const RecommendationItem& item : fresh->items) {
        QVERIFY(!item.reason.isEmpty());
        QCOMPARE(item.source, QStringLiteral("local"));
        QVERIFY(item.track.path.has_filename());
    }
    // Без статистики «Похоже на любимое» строить не на чем.
    QVERIFY(findShelf(shelves, QStringLiteral("similar")) == nullptr);
}

void TestRecommendations::favoriteArtistAppearsInSimilarAndCurrentExcluded() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    std::vector<Track> tracks;
    std::vector<Track> portishead;
    for (int i = 0; i < 3; ++i) {
        const QString file = createFile(dir, QStringLiteral("portishead%1.mp3").arg(i));
        QVERIFY(!file.isEmpty());
        portishead.push_back(
            makeTrack(file, QStringLiteral("Portishead"), QStringLiteral("Dummy"),
                      QStringLiteral("trip hop")));
    }
    for (int i = 0; i < 2; ++i) {
        const QString file = createFile(dir, QStringLiteral("other%1.mp3").arg(i));
        QVERIFY(!file.isEmpty());
        tracks.push_back(makeTrack(file, QStringLiteral("Other %1").arg(i)));
    }
    for (const Track& track : portishead) tracks.push_back(track);

    // Дослушанные события: у Portishead максимальная аффинность за 30 дней.
    for (const Track& track : portishead) {
        stats.recordPlay(track, track.durationMs, nowMs() - 60'000);
    }

    RecommendationEngine engine(tracks, stats);
    engine.setCurrentTrack(portishead.front().path);
    const QList<RecommendationShelf> shelves = engine.build();

    const RecommendationShelf* similar = findShelf(shelves, QStringLiteral("similar"));
    QVERIFY(similar != nullptr);
    QVERIFY(!similar->items.isEmpty());

    // Текущий трек не рекомендуем.
    QVERIFY(!containsPath(*similar, portishead.front().path));
    // Другие треки любимого артиста попадают в полку.
    const bool hasFavorite = containsPath(*similar, portishead.at(1).path) ||
                             containsPath(*similar, portishead.at(2).path);
    QVERIFY(hasFavorite);
}

void TestRecommendations::missingFilesExcluded() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    const QString existing = createFile(dir, QStringLiteral("existing.mp3"));
    QVERIFY(!existing.isEmpty());

    std::vector<Track> tracks;
    tracks.push_back(makeTrack(existing, QStringLiteral("Real Artist")));
    tracks.push_back(makeTrack(dir.filePath(QStringLiteral("missing.mp3")),
                               QStringLiteral("Ghost Artist")));

    RecommendationEngine engine(tracks, stats);
    const QList<RecommendationShelf> shelves = engine.build();

    const RecommendationShelf* fresh = findShelf(shelves, QStringLiteral("new"));
    QVERIFY(fresh != nullptr);
    QCOMPARE(fresh->items.size(), 1);
    QCOMPARE(fresh->items.front().track.path, pathFromDb(existing));
}

void TestRecommendations::diversificationLimitsArtist() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    std::vector<Track> tracks;
    // 4 трека одного артиста + 14 уникальных: полку можно заполнить, не
    // ослабляя ограничение «не больше 2 треков одного артиста».
    for (int i = 0; i < 4; ++i) {
        const QString file = createFile(dir, QStringLiteral("same%1.mp3").arg(i));
        QVERIFY(!file.isEmpty());
        tracks.push_back(makeTrack(file, QStringLiteral("Prolific Artist")));
    }
    for (int i = 0; i < 14; ++i) {
        const QString file = createFile(dir, QStringLiteral("unique%1.mp3").arg(i));
        QVERIFY(!file.isEmpty());
        tracks.push_back(makeTrack(file, QStringLiteral("Artist %1").arg(i)));
    }

    RecommendationEngine engine(tracks, stats);
    engine.setSeed(7);
    const QList<RecommendationShelf> shelves = engine.build();

    const RecommendationShelf* fresh = findShelf(shelves, QStringLiteral("new"));
    QVERIFY(fresh != nullptr);
    QCOMPARE(fresh->items.size(), RecommendationEngine::kShelfLimit);
    QVERIFY(countByArtist(*fresh, QStringLiteral("Prolific Artist")) <= 2);
}

void TestRecommendations::deterministicOrder() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    std::vector<Track> tracks;
    for (int i = 0; i < 6; ++i) {
        const QString file = createFile(dir, QStringLiteral("track%1.mp3").arg(i));
        QVERIFY(!file.isEmpty());
        tracks.push_back(makeTrack(file, QStringLiteral("Artist %1").arg(i % 3)));
    }

    RecommendationEngine engine(tracks, stats);
    engine.setSeed(12345);
    const QList<RecommendationShelf> first = engine.build();
    const QList<RecommendationShelf> second = engine.build();

    QCOMPARE(first.size(), second.size());
    for (int s = 0; s < first.size(); ++s) {
        QCOMPARE(first.at(s).id, second.at(s).id);
        QCOMPARE(first.at(s).items.size(), second.at(s).items.size());
        for (int i = 0; i < first.at(s).items.size(); ++i) {
            QCOMPARE(first.at(s).items.at(i).track.path,
                     second.at(s).items.at(i).track.path);
            QCOMPARE(first.at(s).items.at(i).score,
                     second.at(s).items.at(i).score);
        }
    }
}

void TestRecommendations::genresShelfUsesTopTags() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    std::vector<Track> tracks;
    const QString jazz1 = createFile(dir, QStringLiteral("jazz1.mp3"));
    const QString jazz2 = createFile(dir, QStringLiteral("jazz2.mp3"));
    const QString rock = createFile(dir, QStringLiteral("rock.mp3"));
    QVERIFY(!jazz1.isEmpty() && !jazz2.isEmpty() && !rock.isEmpty());

    const Track played = makeTrack(jazz1, QStringLiteral("Jazzman"),
                                   QStringLiteral("Album"), QStringLiteral("Jazz"));
    tracks.push_back(played);
    tracks.push_back(makeTrack(jazz2, QStringLiteral("Other Jazz"),
                               QStringLiteral("Album"), QStringLiteral("Jazz")));
    tracks.push_back(makeTrack(rock, QStringLiteral("Rock Band"),
                               QStringLiteral("Album"), QStringLiteral("Rock")));

    stats.recordPlay(played, played.durationMs, nowMs() - 60'000);

    RecommendationEngine engine(tracks, stats);
    const QList<RecommendationShelf> shelves = engine.build();

    const RecommendationShelf* genres = findShelf(shelves, QStringLiteral("genres"));
    QVERIFY(genres != nullptr);
    QVERIFY(!genres->items.isEmpty());
    QVERIFY(containsPath(*genres, pathFromDb(jazz2)));
    QVERIFY(!containsPath(*genres, pathFromDb(rock)));
}

void TestRecommendations::serviceDebouncesStatsChanges() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString musicDir = dir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir));
    for (int i = 0; i < 3; ++i) {
        const QString file = createFile(dir, QStringLiteral("music/track%1.mp3").arg(i));
        QVERIFY(!file.isEmpty());
    }

    static int connectionCounter = 0;
    Database db(QStringLiteral("recommendation-test-%1").arg(++connectionCounter));
    QVERIFY(db.open(dir.filePath(QStringLiteral("library.db"))));
    QVERIFY(db.migrate());

    MusicLibrary library(db);
    library.scan(pathFromDb(musicDir));
    QCOMPARE(library.tracks().size(), std::size_t(3));

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    RecommendationService service(library, stats);
    service.setDebounceInterval(20);

    QSignalSpy spy(&service, &RecommendationService::shelvesChanged);
    service.refresh();
    QCOMPARE(spy.count(), 1);
    QVERIFY(!service.shelves().isEmpty());

    // Два события подряд должны дать один дебаунснутый пересчёт.
    stats.recordPlay(library.tracks().at(0), 1000, nowMs());
    stats.recordPlay(library.tracks().at(1), 1000, nowMs());
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, 2000);

    QTest::qWait(60);
    QCOMPARE(spy.count(), 2);
}

QTEST_GUILESS_MAIN(TestRecommendations)
#include "test_recommendations.moc"
