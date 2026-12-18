#include "library/Track.hpp"
#include "stats/ListeningStats.hpp"
#include "stats/PlaybackTracker.hpp"
#include "stats/StatsDatabase.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

namespace {

Track makeTrack(const QString& path, qint64 durationMs) {
    Track track;
    track.path = pathFromDb(path);
    track.title = QStringLiteral("Title");
    track.artist = QStringLiteral("Artist");
    track.album = QStringLiteral("Album");
    track.durationMs = durationMs;
    return track;
}

void playFromTo(PlaybackTracker& tracker, qint64 fromMs, qint64 toMs,
                qint64 stepMs = 1'000) {
    tracker.onPositionChanged(fromMs);
    for (qint64 position = fromMs + stepMs; position <= toMs; position += stepMs) {
        tracker.onPositionChanged(position);
    }
}

}  // namespace

class TestPlaybackTracker : public QObject {
    Q_OBJECT

private slots:
    void partialSessionIsRecordedLive();
    void discardRemovesPartialSession();
    void longSessionIsRecorded();
    void seekIsNotCounted();
    void pauseIsNotCounted();
    void finishedTrackIsCompleted();
    void trackSwitchFlushesSession();
    void sameTrackDoesNotResetSession();
};

void TestPlaybackTracker::partialSessionIsRecordedLive() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY(stats.isReady());

    PlaybackTracker tracker(stats);
    const Track track = makeTrack(QStringLiteral("/music/a.mp3"), 180'000);
    tracker.setCurrentTrack(track);
    tracker.onStateChanged(true);
    playFromTo(tracker, 0, 5'000);

    // Частично прослушанный трек виден в статистике ещё до переключения.
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(5'000));
    QCOMPARE(stats.playCountFor(track.path), 1);

    // Прогресс дописывается в ту же строку, счётчик прослушиваний не растёт.
    playFromTo(tracker, 5'000, 10'000);
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(10'000));

    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/b.mp3"), 180'000));
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(10'000));
    QCOMPARE(stats.playCountFor(track.path), 1);
}

void TestPlaybackTracker::discardRemovesPartialSession() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY(stats.isReady());

    PlaybackTracker tracker(stats);
    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/a.mp3"), 180'000));
    tracker.onStateChanged(true);
    playFromTo(tracker, 0, 5'000);
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);

    tracker.discard();
    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 0);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(0));
}

void TestPlaybackTracker::longSessionIsRecorded() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY(stats.isReady());

    PlaybackTracker tracker(stats);
    const Track track = makeTrack(QStringLiteral("/music/a.mp3"), 180'000);
    tracker.setCurrentTrack(track);
    tracker.onStateChanged(true);
    playFromTo(tracker, 0, 120'000);

    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/b.mp3"), 180'000));

    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(120'000));
    QCOMPARE(stats.playCountFor(track.path), 1);
}

void TestPlaybackTracker::seekIsNotCounted() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY(stats.isReady());

    PlaybackTracker tracker(stats);
    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/a.mp3"), 300'000));
    tracker.onStateChanged(true);

    playFromTo(tracker, 0, 25'000);
    // Перемотка вперёд на минуту не должна добавить её к статистике.
    tracker.onPositionChanged(70'000);
    playFromTo(tracker, 70'000, 75'000);

    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/b.mp3"), 300'000));

    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(30'000));
}

void TestPlaybackTracker::pauseIsNotCounted() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY(stats.isReady());

    PlaybackTracker tracker(stats);
    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/a.mp3"), 300'000));
    tracker.onStateChanged(true);
    playFromTo(tracker, 0, 20'000);

    tracker.onStateChanged(false);
    tracker.onPositionChanged(20'000);
    tracker.onStateChanged(true);
    playFromTo(tracker, 20'000, 40'000);

    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/b.mp3"), 300'000));

    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(40'000));
}

void TestPlaybackTracker::finishedTrackIsCompleted() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY(stats.isReady());

    PlaybackTracker tracker(stats);
    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/short.mp3"), 10'000));
    tracker.onStateChanged(true);
    playFromTo(tracker, 0, 10'000);
    tracker.onMediaFinished();

    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(10'000));

    const QString exportFile = dir.filePath(QStringLiteral("stats.json"));
    QVERIFY2(stats.save(pathFromDb(exportFile)), qPrintable(stats.lastError()));

    QFile file(exportFile);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    const QJsonArray plays = document.object().value(QStringLiteral("plays")).toArray();
    QCOMPARE(plays.size(), 1);
    QVERIFY(plays.at(0).toObject().value(QStringLiteral("completed")).toBool());
}

void TestPlaybackTracker::trackSwitchFlushesSession() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY(stats.isReady());

    PlaybackTracker tracker(stats);
    const Track first = makeTrack(QStringLiteral("/music/a.mp3"), 200'000);
    tracker.setCurrentTrack(first);
    tracker.onStateChanged(true);
    playFromTo(tracker, 0, 40'000);

    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/b.mp3"), 200'000));

    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.playCountFor(first.path), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(40'000));
}

void TestPlaybackTracker::sameTrackDoesNotResetSession() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY(stats.isReady());

    PlaybackTracker tracker(stats);
    const Track track = makeTrack(QStringLiteral("/music/a.mp3"), 200'000);
    tracker.setCurrentTrack(track);
    tracker.onStateChanged(true);
    playFromTo(tracker, 0, 15'000);

    tracker.setCurrentTrack(track);
    playFromTo(tracker, 15'000, 35'000);

    tracker.setCurrentTrack(makeTrack(QStringLiteral("/music/b.mp3"), 200'000));

    QCOMPARE(stats.totalPlays(ListeningStats::Period::AllTime), 1);
    QCOMPARE(stats.totalListeningMs(ListeningStats::Period::AllTime), qint64(35'000));
}

QTEST_GUILESS_MAIN(TestPlaybackTracker)

#include "test_playback_tracker.moc"
