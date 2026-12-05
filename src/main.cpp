#include <QApplication>

#include "audio/AudioEngine.hpp"
#include "gui/MainWindow.hpp"
#include "library/MusicLibrary.hpp"
#include "library/Playlist.hpp"
#include "library/Track.hpp"
#include "stats/ListeningStats.hpp"
#include "stats/PlaybackTracker.hpp"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("AudioPlayer"));
    app.setApplicationName(QStringLiteral("LOCAL AUDIO PLAYER"));

    AudioEngine engine;
    MusicLibrary library;
    Playlist playlist;
    ListeningStats stats;
    PlaybackTracker tracker(stats);

    QObject::connect(&playlist, &Playlist::currentChanged, &tracker,
                     [&playlist, &tracker](int index) {
                         if (index >= 0 && index < playlist.size()) {
                             tracker.setCurrentTrack(playlist.at(index));
                         } else {
                             tracker.setCurrentTrack(Track{});
                         }
                     });
    QObject::connect(&engine, &AudioEngine::positionChanged, &tracker,
                     &PlaybackTracker::onPositionChanged);
    QObject::connect(&engine, &AudioEngine::stateChanged, &tracker,
                     &PlaybackTracker::onStateChanged);
    QObject::connect(&engine, &AudioEngine::mediaFinished, &tracker,
                     &PlaybackTracker::onMediaFinished);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &tracker,
                     &PlaybackTracker::flush);

    library.scan(AUDIOPLAYER_ASSETS_DIR "/music");
    for (const Track& track : library.tracks()) playlist.add(track);
    if (playlist.size() > 0) playlist.setCurrentIndex(0);

    MainWindow window(engine, library, playlist, stats);
    window.show();

    return app.exec();
}
