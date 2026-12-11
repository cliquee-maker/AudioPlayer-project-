#include "db/Database.hpp"
#include "library/MusicLibrary.hpp"
#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"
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

RecommendationShelf makeShelf(const QString& id, const QList<const Track*>& tracks) {
    RecommendationShelf shelf;
    shelf.id = id;
    for (const Track* track : tracks) {
        RecommendationItem item;
        item.track = *track;
        item.score = 1.0;
        shelf.items.append(item);
    }
    return shelf;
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
    void serviceRefreshesOnScheduleOnly();
    void applyRecommendationsFillsFolders();
    void applyRecommendationsKeepsUserPlaylists();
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

void TestRecommendations::serviceRefreshesOnScheduleOnly() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString musicDir = dir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir));
    for (int i = 0; i < 4; ++i) {
        const QString file = createFile(dir, QStringLiteral("music/track%1.mp3").arg(i));
        QVERIFY(!file.isEmpty());
    }

    static int connectionCounter = 0;
    Database db(QStringLiteral("recommendation-test-%1").arg(++connectionCounter));
    QVERIFY(db.open(dir.filePath(QStringLiteral("library.db"))));
    QVERIFY(db.migrate());

    MusicLibrary library(db);
    library.scan(pathFromDb(musicDir));
    QCOMPARE(library.tracks().size(), std::size_t(4));

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(stats.isReady(), qPrintable(stats.lastError()));

    RecommendationService service(library, stats);
    QCOMPARE(service.refreshInterval(), RecommendationService::kDefaultRefreshIntervalMs);
    service.setRefreshInterval(80);

    QSignalSpy spy(&service, &RecommendationService::shelvesChanged);
    service.refresh();
    QCOMPARE(spy.count(), 1);
    QVERIFY(!service.shelves().isEmpty());

    // Прослушивания и смена текущего трека не пересобирают полки в реальном времени.
    stats.recordPlay(library.tracks().at(0), 1000, nowMs());
    stats.recordPlay(library.tracks().at(1), 1000, nowMs());
    service.setCurrentTrack(library.tracks().at(2).path);
    QTest::qWait(30);
    QCOMPARE(spy.count(), 1);

    // Полки обновляются только по истечении заданного интервала.
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, 1000);

    // Та же связка, что в main(): полки сервиса попадают в папки store.
    PlaylistStore store;
    store.ensureRecommended();
    QObject::connect(&service, &RecommendationService::shelvesChanged, &store,
                     [&service, &store] {
                         store.applyRecommendations(service.shelves());
                     });
    service.refresh();
    // Набор полок зависит от истории (у нового пользователя только «new»),
    // поэтому проверяем, что хоть одна рекомендательная папка наполнилась.
    int recommended = 0;
    for (const PlaylistStore::Entry& entry : store.playlists()) {
        if (entry.kind == PlaylistStore::Kind::Recommendation) {
            recommended += entry.playlist->size();
        }
    }
    QVERIFY(recommended > 0);
}

void TestRecommendations::applyRecommendationsFillsFolders() {
    PlaylistStore store;
    store.ensureRecommended();
    QCOMPARE(store.playlists().size(), std::size_t(4));

    const Track first = makeTrack(QStringLiteral("/music/a.mp3"), QStringLiteral("A"));
    const Track second = makeTrack(QStringLiteral("/music/b.mp3"), QStringLiteral("B"));
    const QList<RecommendationShelf> shelves = {
        makeShelf(QStringLiteral("similar"), {&first, &second}),
        makeShelf(QStringLiteral("evening"), {&first}),
    };
    store.applyRecommendations(shelves);

    QCOMPARE(store.find(QStringLiteral("Похожее на любимое"))->playlist->size(), 2);
    QCOMPARE(store.find(QStringLiteral("Для вечера"))->playlist->size(), 1);
    QCOMPARE(store.find(QStringLiteral("Любимые жанры"))->playlist->size(), 0);

    // Повторный вызов заменяет содержимое, а не добавляет поверх.
    store.applyRecommendations({shelves.at(0)});
    QCOMPARE(store.find(QStringLiteral("Похожее на любимое"))->playlist->size(), 2);
    // Полка, которой больше нет, очищает папку.
    QCOMPARE(store.find(QStringLiteral("Для вечера"))->playlist->size(), 0);
}

void TestRecommendations::applyRecommendationsKeepsUserPlaylists() {
    PlaylistStore store;
    QVERIFY(store.create(QStringLiteral("Любимые жанры")));
    store.ensureRecommended();

    const Track track = makeTrack(QStringLiteral("/music/c.mp3"), QStringLiteral("C"));
    const QList<RecommendationShelf> shelves = {
        makeShelf(QStringLiteral("genres"), {&track}),
    };
    store.applyRecommendations(shelves);

    const PlaylistStore::Entry* genres = store.find(QStringLiteral("Любимые жанры"));
    QVERIFY(genres != nullptr);
    QVERIFY(genres->kind == PlaylistStore::Kind::User);
    QCOMPARE(genres->playlist->size(), 0);
}

QTEST_GUILESS_MAIN(TestRecommendations)
#include "test_recommendations.moc"
