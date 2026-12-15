#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

Track makeTrack(const QString& title) {
    Track track;
    track.title = title;
    track.artist = QStringLiteral("Artist");
    track.path = std::filesystem::path("music") / title.toStdString();
    return track;
}

}  // namespace

class PlaylistStoreTest : public QObject {
    Q_OBJECT
private slots:
    void createTrimsNameAndEmits();
    void createRejectsBlankAndDuplicate();
    void ensureRecommendedIsIdempotent();
    void addTrackGrowsPlaylistAndEmits();
    void removeTrackRemovesSelectedEntry();
    void removePlaylistOnlyRemovesUserPlaylist();
    void saveLoadRoundTrip();
    void loadFailureLeavesStoreUntouched();
};

void PlaylistStoreTest::createTrimsNameAndEmits() {
    PlaylistStore store;
    QSignalSpy changed(&store, &PlaylistStore::changed);

    QVERIFY(store.create(QStringLiteral("  Вечер  ")));

    QCOMPARE(static_cast<int>(store.playlists().size()), 1);
    const PlaylistStore::Entry& entry = store.playlists().front();
    QCOMPARE(entry.name, QStringLiteral("Вечер"));
    QCOMPARE(static_cast<int>(entry.kind), static_cast<int>(PlaylistStore::Kind::User));
    QVERIFY(entry.playlist != nullptr);
    QCOMPARE(entry.playlist->size(), 0);
    QCOMPARE(changed.count(), 1);
}

void PlaylistStoreTest::createRejectsBlankAndDuplicate() {
    PlaylistStore store;
    QVERIFY(store.create(QStringLiteral("Утро")));

    QSignalSpy changed(&store, &PlaylistStore::changed);
    QVERIFY(!store.create(QStringLiteral("   ")));
    QVERIFY(!store.create(QStringLiteral("утро")));

    QCOMPARE(static_cast<int>(store.playlists().size()), 1);
    QCOMPARE(changed.count(), 0);
}

void PlaylistStoreTest::ensureRecommendedIsIdempotent() {
    PlaylistStore store;
    store.ensureRecommended();

    const QStringList expected = {
        QStringLiteral("Похожее на любимое"), QStringLiteral("Любимые жанры"),
        QStringLiteral("Для вечера"), QStringLiteral("Новое из библиотеки")};
    QCOMPARE(static_cast<int>(store.playlists().size()), 4);
    for (int i = 0; i < expected.size(); ++i) {
        const PlaylistStore::Entry& entry = store.playlists()[static_cast<std::size_t>(i)];
        QCOMPARE(entry.name, expected.at(i));
        QCOMPARE(static_cast<int>(entry.kind),
                 static_cast<int>(PlaylistStore::Kind::Recommendation));
        QCOMPARE(entry.playlist->size(), 0);
    }

    QSignalSpy changed(&store, &PlaylistStore::changed);
    store.ensureRecommended();
    QCOMPARE(static_cast<int>(store.playlists().size()), 4);
    QCOMPARE(changed.count(), 0);
}

void PlaylistStoreTest::addTrackGrowsPlaylistAndEmits() {
    PlaylistStore store;
    QVERIFY(!store.addTrack(QStringLiteral("нет такого"), makeTrack(QStringLiteral("x"))));

    QVERIFY(store.create(QStringLiteral("Вечер")));
    QSignalSpy changed(&store, &PlaylistStore::changed);

    // Имя ищется без учёта регистра, сигнал приходит от Playlist.
    QVERIFY(store.addTrack(QStringLiteral("вечер"), makeTrack(QStringLiteral("song"))));

    const PlaylistStore::Entry* entry = store.find(QStringLiteral("ВЕЧЕР"));
    QVERIFY(entry != nullptr);
    QCOMPARE(entry->playlist->size(), 1);
    QCOMPARE(entry->playlist->at(0).title, QStringLiteral("song"));
    QCOMPARE(changed.count(), 1);
}

void PlaylistStoreTest::removeTrackRemovesSelectedEntry() {
    PlaylistStore store;
    QVERIFY(store.create(QStringLiteral("Вечер")));
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), makeTrack(QStringLiteral("a"))));
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), makeTrack(QStringLiteral("b"))));

    QSignalSpy changed(&store, &PlaylistStore::changed);
    QVERIFY(!store.removeTrack(QStringLiteral("нет такого"), 0));
    QVERIFY(!store.removeTrack(QStringLiteral("Вечер"), -1));
    QVERIFY(!store.removeTrack(QStringLiteral("Вечер"), 2));
    QCOMPARE(changed.count(), 0);

    QVERIFY(store.removeTrack(QStringLiteral("вечер"), 0));
    const PlaylistStore::Entry* entry = store.find(QStringLiteral("Вечер"));
    QVERIFY(entry != nullptr);
    QCOMPARE(entry->playlist->size(), 1);
    QCOMPARE(entry->playlist->at(0).title, QStringLiteral("b"));
    QCOMPARE(changed.count(), 1);
}

void PlaylistStoreTest::removePlaylistOnlyRemovesUserPlaylist() {
    PlaylistStore store;
    store.ensureRecommended();
    QVERIFY(store.create(QStringLiteral("Утро")));
    QVERIFY(store.addTrack(QStringLiteral("Утро"), makeTrack(QStringLiteral("song"))));

    QSignalSpy changed(&store, &PlaylistStore::changed);
    // Рекомендательные папки и несуществующие имена не удаляются.
    QVERIFY(!store.removePlaylist(QStringLiteral("Для вечера")));
    QVERIFY(!store.removePlaylist(QStringLiteral("нет такого")));
    QCOMPARE(changed.count(), 0);
    QCOMPARE(static_cast<int>(store.playlists().size()), 5);

    QVERIFY(store.removePlaylist(QStringLiteral("  утро  ")));
    QVERIFY(store.find(QStringLiteral("Утро")) == nullptr);
    QCOMPARE(static_cast<int>(store.playlists().size()), 4);
    QCOMPARE(changed.count(), 1);

    // Имя удалённого плейлиста можно использовать снова.
    QVERIFY(store.create(QStringLiteral("Утро")));
}

void PlaylistStoreTest::saveLoadRoundTrip() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    PlaylistStore store;
    store.ensureRecommended();
    QVERIFY(store.addTrack(QStringLiteral("Для вечера"), makeTrack(QStringLiteral("rec"))));
    QVERIFY(store.create(QStringLiteral("Вечер")));

    Track full = makeTrack(QStringLiteral("full"));
    full.album = QStringLiteral("Альбом");
    full.trackNumber = 3;
    full.durationMs = 123456;
    full.coverData = QByteArrayLiteral("cover-bytes");
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), full));
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), makeTrack(QStringLiteral("plain"))));

    const auto pathFor = [&dir](const QString& name) {
        return std::filesystem::u8path(dir.filePath(name).toStdString());
    };
    QVERIFY(store.save(pathFor(QStringLiteral("playlists.plst"))));

    PlaylistStore loaded;
    QVERIFY(loaded.load(pathFor(QStringLiteral("playlists.plst"))));

    const QStringList names = {
        QStringLiteral("Похожее на любимое"), QStringLiteral("Любимые жанры"),
        QStringLiteral("Для вечера"), QStringLiteral("Новое из библиотеки"),
        QStringLiteral("Вечер")};
    QCOMPARE(static_cast<int>(loaded.playlists().size()), names.size());
    for (int i = 0; i < names.size(); ++i) {
        const PlaylistStore::Entry& entry =
            loaded.playlists()[static_cast<std::size_t>(i)];
        QCOMPARE(entry.name, names.at(i));
        const auto expectedKind = i == names.size() - 1 ? PlaylistStore::Kind::User
                                                        : PlaylistStore::Kind::Recommendation;
        QCOMPARE(static_cast<int>(entry.kind), static_cast<int>(expectedKind));
    }

    const PlaylistStore::Entry* rec = loaded.find(QStringLiteral("Для вечера"));
    QVERIFY(rec != nullptr);
    QCOMPARE(rec->playlist->size(), 1);
    QCOMPARE(rec->playlist->at(0).title, QStringLiteral("rec"));

    const PlaylistStore::Entry* user = loaded.find(QStringLiteral("Вечер"));
    QVERIFY(user != nullptr);
    QCOMPARE(user->playlist->size(), 2);
    const Track& restored = user->playlist->at(0);
    QCOMPARE(restored.title, QStringLiteral("full"));
    QCOMPARE(restored.artist, QStringLiteral("Artist"));
    QCOMPARE(restored.album, QStringLiteral("Альбом"));
    QCOMPARE(restored.trackNumber, 3);
    QCOMPARE(restored.durationMs, qint64{123456});
    QCOMPARE(restored.coverData, QByteArrayLiteral("cover-bytes"));
    QVERIFY(restored.path == std::filesystem::path("music") / "full");
    QCOMPARE(user->playlist->at(1).title, QStringLiteral("plain"));

    // Загруженные рекомендательные папки не дублируются.
    loaded.ensureRecommended();
    QCOMPARE(static_cast<int>(loaded.playlists().size()), names.size());

    // Отсутствующую родительскую папку save() не создаёт.
    QVERIFY(!store.save(
        pathFor(QStringLiteral("missing/sub/playlists.plst"))));
}

void PlaylistStoreTest::loadFailureLeavesStoreUntouched() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    PlaylistStore store;
    QVERIFY(store.create(QStringLiteral("Вечер")));
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), makeTrack(QStringLiteral("keep"))));

    const auto pathFor = [&dir](const QString& name) {
        return std::filesystem::u8path(dir.filePath(name).toStdString());
    };
    const auto writeFile = [&dir](const QString& name, const QByteArray& data) {
        QFile file(dir.filePath(name));
        if (!file.open(QIODevice::WriteOnly)) return false;
        return file.write(data) == data.size();
    };

    QVERIFY(!store.load(pathFor(QStringLiteral("absent.plst"))));

    QVERIFY(writeFile(QStringLiteral("broken.plst"), QByteArrayLiteral("{not json")));
    QVERIFY(!store.load(pathFor(QStringLiteral("broken.plst"))));

    const QByteArray duplicates =
        "{\"playlists\":[{\"name\":\"Вечер\",\"kind\":\"user\",\"tracks\":[]},"
        "{\"name\":\"вечер\",\"kind\":\"user\",\"tracks\":[]}]}";
    QVERIFY(writeFile(QStringLiteral("duplicates.plst"), duplicates));
    QVERIFY(!store.load(pathFor(QStringLiteral("duplicates.plst"))));

    QCOMPARE(static_cast<int>(store.playlists().size()), 1);
    const PlaylistStore::Entry* entry = store.find(QStringLiteral("Вечер"));
    QVERIFY(entry != nullptr);
    QCOMPARE(entry->playlist->size(), 1);
    QCOMPARE(entry->playlist->at(0).title, QStringLiteral("keep"));
}

QTEST_GUILESS_MAIN(PlaylistStoreTest)
#include "test_playliststore.moc"
