#include "audio/AudioEngine.hpp"
#include "gui/ControlPanel.hpp"
#include "gui/MprisController.hpp"
#include "library/Playlist.hpp"
#include "library/Track.hpp"

#include <QBuffer>
#include <QCoreApplication>
#include <QDBusObjectPath>
#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMediaDevices>
#include <QSignalSpy>
#include <QSlider>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QToolButton>
#include <QUrl>
#include <QtTest>

#include <memory>

namespace {

bool writeSilentWav(const QString& filePath, int durationSeconds = 2) {
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const quint32 dataSize = static_cast<quint32>(16000 * durationSeconds);
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + dataSize);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1)
        << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << dataSize;
    file.write(QByteArray(static_cast<int>(dataSize), '\0'));
    return true;
}

QByteArray samplePng() {
    QByteArray bytes;
    QImage img(16, 16, QImage::Format_RGB32);
    img.fill(Qt::blue);
    QBuffer buf(&bytes);
    if (buf.open(QIODevice::WriteOnly)) img.save(&buf, "PNG");
    return bytes;
}

Track makeTrack(const QString& filePath, const QString& title,
                const QString& artist, const QString& album, int number,
                qint64 durationMs, const QByteArray& cover = {}) {
    Track track;
    track.path = std::filesystem::u8path(filePath.toStdString());
    track.title = title;
    track.artist = artist;
    track.album = album;
    track.trackNumber = number;
    track.durationMs = durationMs;
    track.coverData = cover;
    return track;
}

}  // namespace

class TestMpris : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void rootAdaptorPropertiesAndActions();
    void metadataReportsTrackFieldsLengthArtAndTrackId();
    void transportControlsAndCapabilities();
    void seekAndSetPositionValidateTrackIdAndEmitSeeked();
    void volumeLoopStatusAndShuffleSyncWithControlPanel();
    void audioEngineTracksOutputChangesAndPreservesVolume();
};

void TestMpris::initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("AudioPlayerTests"));
    QCoreApplication::setApplicationName(QStringLiteral("MprisTests"));
}

void TestMpris::rootAdaptorPropertiesAndActions() {
    AudioEngine engine;
    Playlist playlist;
    MprisController mpris(engine, playlist);
    MprisRootAdaptor* root = mpris.rootAdaptor();
    QVERIFY(root != nullptr);

    QCOMPARE(root->identity(), QStringLiteral("LOCAL AUDIO PLAYER"));
    QCOMPARE(root->desktopEntry(), QStringLiteral("local-audio-player"));
    QVERIFY(root->canQuit());
    QVERIFY(root->canRaise());
    QVERIFY(!root->canSetFullscreen());
    QVERIFY(!root->fullscreen());
    QVERIFY(!root->hasTrackList());
    QCOMPARE(root->supportedUriSchemes(), QStringList({QStringLiteral("file")}));
    QVERIFY(root->supportedMimeTypes().contains(QStringLiteral("audio/mpeg")));

    QSignalSpy raiseSpy(&mpris, &MprisController::raiseRequested);
    QSignalSpy quitSpy(&mpris, &MprisController::quitRequested);
    root->Raise();
    root->Quit();
    QCOMPARE(raiseSpy.count(), 1);
    QCOMPARE(quitSpy.count(), 1);
}

void TestMpris::metadataReportsTrackFieldsLengthArtAndTrackId() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString wav = dir.filePath(QStringLiteral("song.wav"));
    QVERIFY(writeSilentWav(wav));

    AudioEngine engine;
    Playlist playlist;
    auto mpris = std::make_unique<MprisController>(engine, playlist);
    MprisPlayerAdaptor* player = mpris->playerAdaptor();
    QVERIFY(player != nullptr);

    // Empty playlist -> NoTrack.
    const QVariantMap emptyMeta = player->metadata();
    QCOMPARE(emptyMeta.value(QStringLiteral("mpris:trackid"))
                 .value<QDBusObjectPath>()
                 .path(),
             QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack"));

    const QByteArray cover = samplePng();
    QVERIFY(!cover.isEmpty());
    playlist.add(makeTrack(wav, QStringLiteral("Roads"),
                           QStringLiteral("Portishead"), QStringLiteral("Dummy"),
                           4, 240'000, cover));
    playlist.setCurrentIndex(0);

    const QVariantMap meta = player->metadata();
    const QDBusObjectPath trackId =
        meta.value(QStringLiteral("mpris:trackid")).value<QDBusObjectPath>();
    QVERIFY(trackId.path().startsWith(
        QStringLiteral("/org/mpris/MediaPlayer2/Track/")));
    QCOMPARE(meta.value(QStringLiteral("mpris:length")).toLongLong(),
             240'000'000LL);
    QCOMPARE(meta.value(QStringLiteral("xesam:title")).toString(),
             QStringLiteral("Roads"));
    QCOMPARE(meta.value(QStringLiteral("xesam:artist")).toStringList(),
             QStringList({QStringLiteral("Portishead")}));
    QCOMPARE(meta.value(QStringLiteral("xesam:album")).toString(),
             QStringLiteral("Dummy"));
    QCOMPARE(meta.value(QStringLiteral("xesam:trackNumber")).toInt(), 4);
    QVERIFY(meta.value(QStringLiteral("xesam:url"))
                .toString()
                .startsWith(QStringLiteral("file://")));

    const QUrl artUrl(meta.value(QStringLiteral("mpris:artUrl")).toString());
    QVERIFY(artUrl.isLocalFile());
    const QString artPath = artUrl.toLocalFile();
    QVERIFY(QFileInfo::exists(artPath));

    // Destroying MprisController cleans up the temporary cover art file.
    mpris.reset();
    QVERIFY(!QFileInfo::exists(artPath));
}

void TestMpris::transportControlsAndCapabilities() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString wav = dir.filePath(QStringLiteral("track.wav"));
    QVERIFY(writeSilentWav(wav));

    AudioEngine engine;
    Playlist playlist;
    MprisController mpris(engine, playlist);
    MprisPlayerAdaptor* player = mpris.playerAdaptor();

    QVERIFY(player->canControl());
    QVERIFY(!player->canPlay());
    QVERIFY(!player->canPause());
    QVERIFY(!player->canGoNext());
    QVERIFY(!player->canGoPrevious());
    QVERIFY(!player->canSeek());
    QCOMPARE(player->playbackStatus(), QStringLiteral("Stopped"));

    playlist.add(makeTrack(wav, QStringLiteral("Track 1"),
                           QStringLiteral("Artist"), QStringLiteral("Album"), 1,
                           2000));
    QVERIFY(player->canPlay());
    QVERIFY(player->canPause());
    QVERIFY(player->canGoNext());
    QVERIFY(player->canGoPrevious());

    // Connecting Playlist::currentChanged -> engine.open just like MainWindow.
    QObject::connect(&playlist, &Playlist::currentChanged, &engine,
                     [&engine, &playlist](int index) {
                         if (index >= 0 && index < playlist.size()) {
                             engine.open(playlist.at(index).path);
                         }
                     });

    QSignalSpy nextSpy(&mpris, &MprisController::nextRequested);
    QSignalSpy prevSpy(&mpris, &MprisController::previousRequested);
    player->Next();
    player->Previous();
    QCOMPARE(nextSpy.count(), 1);
    QCOMPARE(prevSpy.count(), 1);

    // Play selects index 0 when currentIndex is -1.
    player->Play();
    QCOMPARE(playlist.currentIndex(), 0);
    QVERIFY(player->canSeek());
    QTRY_COMPARE(player->playbackStatus(), QStringLiteral("Playing"));

    player->PlayPause();
    QTRY_COMPARE(player->playbackStatus(), QStringLiteral("Paused"));

    player->PlayPause();
    QTRY_COMPARE(player->playbackStatus(), QStringLiteral("Playing"));

    player->Pause();
    QTRY_COMPARE(player->playbackStatus(), QStringLiteral("Paused"));

    player->Stop();
    QTRY_COMPARE(player->playbackStatus(), QStringLiteral("Stopped"));
}

void TestMpris::seekAndSetPositionValidateTrackIdAndEmitSeeked() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString wav = dir.filePath(QStringLiteral("seek.wav"));
    QVERIFY(writeSilentWav(wav, 3));

    AudioEngine engine;
    Playlist playlist;
    MprisController mpris(engine, playlist);
    MprisPlayerAdaptor* player = mpris.playerAdaptor();

    playlist.add(makeTrack(wav, QStringLiteral("Seek Track"),
                           QStringLiteral("Artist"), QStringLiteral("Album"), 1,
                           3000));
    playlist.setCurrentIndex(0);
    QVERIFY(engine.open(playlist.at(0).path));
    QTRY_VERIFY(engine.durationMs() > 0);

    const QDBusObjectPath trackId = player->metadata()
                                        .value(QStringLiteral("mpris:trackid"))
                                        .value<QDBusObjectPath>();
    const QDBusObjectPath wrongId(QStringLiteral("/org/mpris/MediaPlayer2/Track/99999"));

    QSignalSpy seekedSpy(player, &MprisPlayerAdaptor::Seeked);
    player->SetPosition(wrongId, 1'000'000LL);
    QCOMPARE(seekedSpy.count(), 0);

    player->SetPosition(trackId, 1'200'000LL);
    QCOMPARE(seekedSpy.count(), 1);
    QCOMPARE(seekedSpy.at(0).at(0).toLongLong(), 1'200'000LL);

    player->Seek(500'000LL);
    QCOMPARE(seekedSpy.count(), 2);
}

void TestMpris::volumeLoopStatusAndShuffleSyncWithControlPanel() {
    AudioEngine engine;
    Playlist playlist;
    ControlPanel panel(engine, playlist);
    MprisController mpris(engine, playlist);
    MprisPlayerAdaptor* player = mpris.playerAdaptor();

    QSignalSpy propsSpy(&mpris, &MprisController::propertiesChanged);

    player->setVolume(0.45);
    QCOMPARE(qRound(engine.volume()), 45);
    QCOMPARE(qRound(player->volume() * 100.0), 45);
    auto* volumeSlider = panel.findChild<QSlider*>();
    QVERIFY(volumeSlider != nullptr);
    // Locate volume slider (max == 100, seek slider has max == 0).
    for (QSlider* slider : panel.findChildren<QSlider*>()) {
        if (slider->maximum() == 100) {
            QCOMPARE(slider->value(), 45);
        }
    }

    player->setLoopStatus(QStringLiteral("Track"));
    QCOMPARE(playlist.repeat(), Playlist::Repeat::Track);
    QCOMPARE(player->loopStatus(), QStringLiteral("Track"));

    player->setLoopStatus(QStringLiteral("Playlist"));
    QCOMPARE(playlist.repeat(), Playlist::Repeat::Playlist);

    player->setLoopStatus(QStringLiteral("None"));
    QCOMPARE(playlist.repeat(), Playlist::Repeat::Off);

    player->setShuffle(true);
    QVERIFY(playlist.shuffle());
    QVERIFY(player->shuffle());

    QVERIFY(propsSpy.count() >= 4);
}

void TestMpris::audioEngineTracksOutputChangesAndPreservesVolume() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString wav = dir.filePath(QStringLiteral("hotswap.wav"));
    QVERIFY(writeSilentWav(wav, 3));

    AudioEngine engine;
    engine.setVolume(42.0f);
    QVERIFY(engine.open(std::filesystem::u8path(wav.toStdString())));
    QTRY_VERIFY(engine.durationMs() > 0);
    engine.seek(1000);
    engine.play();
    QTRY_COMPARE(engine.playbackState(), AudioEngine::PlaybackState::Playing);

    auto* devices = engine.findChild<QMediaDevices*>();
    QVERIFY(devices != nullptr);
    QVERIFY(QMetaObject::invokeMethod(devices, "audioOutputsChanged",
                                      Qt::DirectConnection));

    QTest::qWait(250);
    QCOMPARE(qRound(engine.volume()), 42);
    QTRY_COMPARE(engine.playbackState(), AudioEngine::PlaybackState::Playing);
}

QTEST_MAIN(TestMpris)
#include "test_mpris.moc"
