#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include "audio/AudioEngine.hpp"
#include "gui/MainWindow.hpp"
#include "library/MusicLibrary.hpp"
#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"
#include "library/Track.hpp"
#include "stats/ListeningStats.hpp"
#include "stats/PlaybackTracker.hpp"

#include <filesystem>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("AudioPlayer"));
    app.setApplicationName(QStringLiteral("LOCAL AUDIO PLAYER"));

    AudioEngine engine;
    MusicLibrary library;
    Playlist playlist;
    PlaylistStore playlistStore;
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

    // Плейлисты обоих видов живут в одном файле в каталоге данных приложения;
    // активная очередь по-прежнему не сохраняется.
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    const QString playlistsPath = QDir(dataDir).filePath(QStringLiteral("playlists.plst"));
    const std::filesystem::path playlistsFile =
        std::filesystem::u8path(playlistsPath.toStdString());

    // Отсутствие файла — первый запуск. Повреждённый файл не удаляем и не
    // загружаем частично: сообщаем и продолжаем, первое изменение перезапишет.
    if (!playlistStore.load(playlistsFile) && QFileInfo::exists(playlistsPath)) {
        qWarning() << "Не удалось загрузить плейлисты из" << playlistsPath;
    }

    // Рекомендательные папки существуют с первого кадра; наполняет их
    // отдельный алгоритм через PlaylistStore::addTrack().
    playlistStore.ensureRecommended();

    // Автосохранение после каждой правки. Подключаем после загрузки, чтобы она
    // сама не перезаписывала файл.
    QObject::connect(&playlistStore, &PlaylistStore::changed, &playlistStore,
                     [&playlistStore, playlistsFile, playlistsPath] {
                         if (!playlistStore.save(playlistsFile)) {
                             qWarning() << "Не удалось сохранить плейлисты в"
                                        << playlistsPath;
                         }
                     });

    library.scan(AUDIOPLAYER_ASSETS_DIR "/music");

    MainWindow window(engine, library, playlist, playlistStore, stats);
    window.show();

    return app.exec();
}
