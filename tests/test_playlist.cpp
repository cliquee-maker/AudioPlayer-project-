#include "library/Playlist.hpp"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

Track makeTrack(const QString& title) {
    Track track;
    track.title = title;
    track.artist = QStringLiteral("Artist");
    track.album = QStringLiteral("Album");
    track.path = std::filesystem::path("music") / title.toStdString();
    return track;
}

QStringList sortedTitles(const Playlist& playlist, int from) {
    QStringList titles;
    for (int i = from; i < playlist.size(); ++i) titles << playlist.at(i).title;
    titles.sort();
    return titles;
}

}  // namespace

class PlaylistTest : public QObject {
    Q_OBJECT
private slots:
    void addAppendsAndEmits();
    void insertShiftsCurrentIndex();
    void insertClampsIndex();
    void removeBeforeCurrentShifts();
    void removeCurrentPicksNext();
    void removeLastCurrentFallsBack();
    void moveKeepsCurrentTrack();
    void moveCurrentFollowsTrack();
    void clearResetsCurrent();
    void setCurrentIndexValidates();
    void repeatAndShuffleRoundTrip();
    void shuffleRestoresOriginalOrderAndCurrentTrack();
    void replaceTracksShufflesFollowingAndSupportsRestore();
    void editsWhileShuffledAreReflectedOnRestore();
    void saveAndLoadRoundTrip();
    void loadInvalidFileLeavesPlaylistUnchanged();
};

void PlaylistTest::addAppendsAndEmits() {
    Playlist playlist;
    QSignalSpy changed(&playlist, &Playlist::changed);

    playlist.add(makeTrack(QStringLiteral("a")));

    QCOMPARE(playlist.size(), 1);
    QCOMPARE(playlist.at(0).title, QStringLiteral("a"));
    QCOMPARE(playlist.currentIndex(), -1);
    QVERIFY(playlist.current() == nullptr);
    QCOMPARE(changed.count(), 1);
}

void PlaylistTest::insertShiftsCurrentIndex() {
    Playlist playlist;
    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));
    playlist.add(makeTrack(QStringLiteral("c")));
    playlist.setCurrentIndex(1);

    QSignalSpy changed(&playlist, &Playlist::changed);
    playlist.insert(0, makeTrack(QStringLiteral("x")));

    QCOMPARE(playlist.size(), 4);
    QCOMPARE(playlist.currentIndex(), 2);
    QVERIFY(playlist.current() != nullptr);
    QCOMPARE(playlist.current()->title, QStringLiteral("b"));
    QCOMPARE(playlist.at(0).title, QStringLiteral("x"));
    QCOMPARE(changed.count(), 1);
}

void PlaylistTest::insertClampsIndex() {
    Playlist playlist;

    playlist.insert(-5, makeTrack(QStringLiteral("first")));
    playlist.insert(100, makeTrack(QStringLiteral("last")));

    QCOMPARE(playlist.size(), 2);
    QCOMPARE(playlist.at(0).title, QStringLiteral("first"));
    QCOMPARE(playlist.at(1).title, QStringLiteral("last"));
}

void PlaylistTest::removeBeforeCurrentShifts() {
    Playlist playlist;
    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));
    playlist.add(makeTrack(QStringLiteral("c")));
    playlist.setCurrentIndex(2);

    playlist.removeAt(0);

    QCOMPARE(playlist.size(), 2);
    QCOMPARE(playlist.currentIndex(), 1);
    QVERIFY(playlist.current() != nullptr);
    QCOMPARE(playlist.current()->title, QStringLiteral("c"));
}

void PlaylistTest::removeCurrentPicksNext() {
    Playlist playlist;
    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));
    playlist.add(makeTrack(QStringLiteral("c")));
    playlist.setCurrentIndex(1);

    QSignalSpy currentChanged(&playlist, &Playlist::currentChanged);
    playlist.removeAt(1);

    QCOMPARE(playlist.size(), 2);
    QCOMPARE(playlist.currentIndex(), 1);
    QVERIFY(playlist.current() != nullptr);
    QCOMPARE(playlist.current()->title, QStringLiteral("c"));
    // Индекс тот же, но воспроизводимый объект сменился — сигнал обязателен.
    QCOMPARE(currentChanged.count(), 1);
    QCOMPARE(currentChanged.at(0).at(0).toInt(), 1);
}

void PlaylistTest::removeLastCurrentFallsBack() {
    Playlist playlist;
    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));
    playlist.setCurrentIndex(1);

    QSignalSpy currentChanged(&playlist, &Playlist::currentChanged);
    playlist.removeAt(1);

    QCOMPARE(playlist.size(), 1);
    QCOMPARE(playlist.currentIndex(), 0);
    QCOMPARE(playlist.current()->title, QStringLiteral("a"));
    QCOMPARE(currentChanged.count(), 1);
    QCOMPARE(currentChanged.at(0).at(0).toInt(), 0);
}

void PlaylistTest::moveKeepsCurrentTrack() {
    Playlist playlist;
    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));
    playlist.add(makeTrack(QStringLiteral("c")));
    playlist.add(makeTrack(QStringLiteral("d")));
    playlist.setCurrentIndex(2);

    playlist.move(0, 3);

    QCOMPARE(playlist.size(), 4);
    QCOMPARE(playlist.currentIndex(), 1);
    QCOMPARE(playlist.current()->title, QStringLiteral("c"));
    QCOMPARE(playlist.at(0).title, QStringLiteral("b"));
    QCOMPARE(playlist.at(3).title, QStringLiteral("a"));
}

void PlaylistTest::moveCurrentFollowsTrack() {
    Playlist playlist;
    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));
    playlist.add(makeTrack(QStringLiteral("c")));
    playlist.setCurrentIndex(2);

    playlist.move(2, 0);

    QCOMPARE(playlist.currentIndex(), 0);
    QCOMPARE(playlist.current()->title, QStringLiteral("c"));
    QCOMPARE(playlist.at(0).title, QStringLiteral("c"));
}

void PlaylistTest::clearResetsCurrent() {
    Playlist playlist;
    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));
    playlist.setCurrentIndex(0);

    QSignalSpy changed(&playlist, &Playlist::changed);
    QSignalSpy currentChanged(&playlist, &Playlist::currentChanged);
    playlist.clear();

    QCOMPARE(playlist.size(), 0);
    QCOMPARE(playlist.currentIndex(), -1);
    QVERIFY(playlist.current() == nullptr);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(currentChanged.count(), 1);
    QCOMPARE(currentChanged.at(0).at(0).toInt(), -1);
}

void PlaylistTest::setCurrentIndexValidates() {
    Playlist playlist;

    playlist.setCurrentIndex(0);
    QCOMPARE(playlist.currentIndex(), -1);

    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));

    QSignalSpy currentChanged(&playlist, &Playlist::currentChanged);
    playlist.setCurrentIndex(1);
    QCOMPARE(playlist.currentIndex(), 1);
    QCOMPARE(currentChanged.count(), 1);

    // Повторный тот же индекс и выход за границы не эмитят сигнал.
    playlist.setCurrentIndex(1);
    playlist.setCurrentIndex(2);
    QCOMPARE(playlist.currentIndex(), 1);
    QCOMPARE(currentChanged.count(), 1);

    playlist.setCurrentIndex(-1);
    QCOMPARE(playlist.currentIndex(), -1);
    QVERIFY(playlist.current() == nullptr);
    QCOMPARE(currentChanged.count(), 2);
}

void PlaylistTest::repeatAndShuffleRoundTrip() {
    Playlist playlist;

    QCOMPARE(static_cast<int>(playlist.repeat()),
             static_cast<int>(Playlist::Repeat::Off));
    QCOMPARE(playlist.shuffle(), false);

    playlist.setRepeat(Playlist::Repeat::Track);
    playlist.setShuffle(true);
    QCOMPARE(static_cast<int>(playlist.repeat()),
             static_cast<int>(Playlist::Repeat::Track));
    QCOMPARE(playlist.shuffle(), true);

    playlist.setRepeat(Playlist::Repeat::Playlist);
    QCOMPARE(static_cast<int>(playlist.repeat()),
             static_cast<int>(Playlist::Repeat::Playlist));
}

void PlaylistTest::shuffleRestoresOriginalOrderAndCurrentTrack() {
    Playlist playlist;
    for (const char* title : {"a", "b", "c", "d", "e"}) {
        playlist.add(makeTrack(QString::fromLatin1(title)));
    }
    playlist.setCurrentIndex(1);

    playlist.setShuffle(true);

    QCOMPARE(playlist.size(), 5);
    QCOMPARE(playlist.currentIndex(), 1);
    QCOMPARE(playlist.at(0).title, QStringLiteral("a"));
    QCOMPARE(playlist.at(1).title, QStringLiteral("b"));
    QCOMPARE(sortedTitles(playlist, 2),
             QStringList({QStringLiteral("c"), QStringLiteral("d"), QStringLiteral("e")}));

    playlist.setShuffle(false);

    QCOMPARE(playlist.currentIndex(), 1);
    QCOMPARE(sortedTitles(playlist, 0),
             QStringList({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"),
                          QStringLiteral("d"), QStringLiteral("e")}));
    QCOMPARE(playlist.at(0).title, QStringLiteral("a"));
    QCOMPARE(playlist.at(1).title, QStringLiteral("b"));
    QCOMPARE(playlist.at(2).title, QStringLiteral("c"));
    QCOMPARE(playlist.at(3).title, QStringLiteral("d"));
    QCOMPARE(playlist.at(4).title, QStringLiteral("e"));
}

void PlaylistTest::replaceTracksShufflesFollowingAndSupportsRestore() {
    Playlist playlist;
    playlist.setShuffle(true);
    QSignalSpy currentChanged(&playlist, &Playlist::currentChanged);

    playlist.replaceTracks({makeTrack(QStringLiteral("a")), makeTrack(QStringLiteral("b")),
                            makeTrack(QStringLiteral("c")), makeTrack(QStringLiteral("d"))});

    QCOMPARE(playlist.size(), 4);
    QCOMPARE(playlist.currentIndex(), 0);
    QCOMPARE(playlist.at(0).title, QStringLiteral("a"));
    QCOMPARE(sortedTitles(playlist, 1),
             QStringList({QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d")}));
    QCOMPARE(currentChanged.count(), 1);
    QCOMPARE(currentChanged.at(0).at(0).toInt(), 0);

    playlist.setShuffle(false);

    QCOMPARE(playlist.currentIndex(), 0);
    QCOMPARE(playlist.at(0).title, QStringLiteral("a"));
    QCOMPARE(playlist.at(1).title, QStringLiteral("b"));
    QCOMPARE(playlist.at(2).title, QStringLiteral("c"));
    QCOMPARE(playlist.at(3).title, QStringLiteral("d"));
}

void PlaylistTest::editsWhileShuffledAreReflectedOnRestore() {
    Playlist playlist;
    for (const char* title : {"a", "b", "c", "d"}) {
        playlist.add(makeTrack(QString::fromLatin1(title)));
    }
    playlist.setCurrentIndex(0);
    playlist.setShuffle(true);

    playlist.add(makeTrack(QStringLiteral("e")));
    int removed = -1;
    for (int i = 0; i < playlist.size(); ++i) {
        if (playlist.at(i).title == QStringLiteral("c")) removed = i;
    }
    QVERIFY(removed >= 0);
    playlist.removeAt(removed);
    playlist.move(0, playlist.size() - 1);

    playlist.setShuffle(false);

    QCOMPARE(playlist.size(), 4);
    QCOMPARE(playlist.currentIndex(), 0);
    QCOMPARE(playlist.at(0).title, QStringLiteral("a"));
    QCOMPARE(playlist.at(1).title, QStringLiteral("b"));
    QCOMPARE(playlist.at(2).title, QStringLiteral("d"));
    QCOMPARE(playlist.at(3).title, QStringLiteral("e"));
}

void PlaylistTest::saveAndLoadRoundTrip() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const std::filesystem::path file =
        std::filesystem::u8path(dir.filePath(QStringLiteral("test.plst")).toStdString());

    Playlist source;
    Track t1 = makeTrack(QStringLiteral("Track One"));
    t1.trackNumber = 1;
    t1.durationMs = 185000;
    t1.coverData = QByteArrayLiteral("PNGDATA");
    Track t2 = makeTrack(QStringLiteral("Трек Два"));
    t2.trackNumber = 2;
    t2.durationMs = 240000;
    source.add(t1);
    source.add(t2);
    source.setRepeat(Playlist::Repeat::Playlist);
    source.setShuffle(true);

    QVERIFY(source.save(file));

    Playlist loaded;
    QSignalSpy changed(&loaded, &Playlist::changed);
    QSignalSpy currentChanged(&loaded, &Playlist::currentChanged);
    QSignalSpy repeatChanged(&loaded, &Playlist::repeatChanged);

    QVERIFY(loaded.load(file));
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded.currentIndex(), 0);
    QCOMPARE(static_cast<int>(loaded.repeat()),
             static_cast<int>(Playlist::Repeat::Playlist));
    QCOMPARE(loaded.shuffle(), true);
    QCOMPARE(loaded.at(0).title, QStringLiteral("Track One"));
    QCOMPARE(loaded.at(0).durationMs, qint64(185000));
    QCOMPARE(loaded.at(0).coverData, QByteArrayLiteral("PNGDATA"));
    QCOMPARE(loaded.at(1).title, QStringLiteral("Трек Два"));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(currentChanged.count(), 1);
    QCOMPARE(repeatChanged.count(), 1);
}

void PlaylistTest::loadInvalidFileLeavesPlaylistUnchanged() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString invalidPath = dir.filePath(QStringLiteral("broken.plst"));
    QFile file(invalidPath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArrayLiteral("{not valid json"));
    file.close();

    Playlist playlist;
    playlist.add(makeTrack(QStringLiteral("Existing")));
    playlist.setCurrentIndex(0);

    QVERIFY(!playlist.load(std::filesystem::u8path(invalidPath.toStdString())));
    QCOMPARE(playlist.size(), 1);
    QCOMPARE(playlist.currentIndex(), 0);
    QCOMPARE(playlist.at(0).title, QStringLiteral("Existing"));
}

QTEST_GUILESS_MAIN(PlaylistTest)
#include "test_playlist.moc"
