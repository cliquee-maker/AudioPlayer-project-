#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>

#include "api/ApiCache.hpp"
#include "api/HttpClient.hpp"
#include "api/ListenBrainzClient.hpp"
#include "api/MusicBrainzClient.hpp"
#include "api/RateLimiter.hpp"
#include "audio/AudioEngine.hpp"
#include "gui/AppTranslator.hpp"
#include "gui/MainWindow.hpp"
#include "gui/ThemeManager.hpp"
#include "library/MusicLibrary.hpp"
#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"
#include "library/Track.hpp"
#include "lyrics/LyricsService.hpp"
#include "recommend/RecommendationService.hpp"
#include "stats/ListeningStats.hpp"
#include "stats/PlaybackTracker.hpp"

#include <filesystem>

namespace {
// В релизной сборке assets лежат рядом с исполняемым файлом; при запуске из
// дерева сборки ищем их относительно рабочего каталога, а путь к исходникам
// используем только как запасной вариант для разработки.
QString resolveMusicDir() {
    const QStringList candidates = {
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("assets/music")),
        QDir::current().filePath(QStringLiteral("assets/music")),
        QStringLiteral(AUDIOPLAYER_ASSETS_DIR "/music"),
    };
    for (const QString& dir : candidates) {
        if (QFileInfo(dir).isDir()) {
            return dir;
        }
    }
    return candidates.constLast();
}
}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("AudioPlayer"));
    app.setApplicationName(QStringLiteral("LOCAL AUDIO PLAYER"));
    app.setApplicationVersion(QStringLiteral(AUDIOPLAYER_VERSION));
    AppTranslator::apply(
        QSettings().value(QStringLiteral("personalization/language"), QStringLiteral("ru"))
            .toString());
    ThemeManager::apply(
        QSettings().value(QStringLiteral("personalization/theme"), QStringLiteral("system"))
            .toString());

    AudioEngine engine;
    MusicLibrary library;
    Playlist playlist;
    PlaylistStore playlistStore;
    ListeningStats stats;
    PlaybackTracker tracker(stats);
    RecommendationService recommendations(library, stats);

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

    // Рекомендательные папки существуют с первого кадра; движок обновляет их
    // при первом запуске или каждые 2 часа.
    playlistStore.ensureRecommended();
    QObject::connect(&recommendations, &RecommendationService::shelvesChanged, &playlistStore,
                     [&recommendations, &playlistStore] {
                         playlistStore.applyRecommendations(recommendations.shelves());
                         QSettings().setValue(QStringLiteral("recommendations/lastUpdatedMs"),
                                              QDateTime::currentMSecsSinceEpoch());
                     });

    // Автосохранение после каждой правки. Подключаем после загрузки, чтобы она
    // сама не перезаписывала файл.
    QObject::connect(&playlistStore, &PlaylistStore::changed, &playlistStore,
                     [&playlistStore, playlistsFile, playlistsPath] {
                         if (!playlistStore.save(playlistsFile)) {
                             qWarning() << "Не удалось сохранить плейлисты в"
                                        << playlistsPath;
                         }
                     });

    library.scan(std::filesystem::u8path(resolveMusicDir().toStdString()));

    LyricsService lyricsService;
    HttpClient mbHttp;
    HttpClient lbHttp;
    RateLimiter mbLimiter(RateLimiter::kMusicBrainzIntervalMs);
    RateLimiter lbLimiter(RateLimiter::kListenBrainzIntervalMs);
    ApiCache apiCache;
    apiCache.pruneExpired();
    MusicBrainzClient musicBrainz(&mbHttp, &mbLimiter, &apiCache);
    ListenBrainzClient listenBrainz(&lbHttp, &lbLimiter, &apiCache);

    MainWindow window(engine, library, playlist, playlistStore, stats,
                      &lyricsService, &musicBrainz, &listenBrainz,
                      &recommendations);

    // MainWindow успевает просканировать сохранённую папку пользователя;
    // обновляем полки сразу, только если папок ещё нет или прошло >= 2 часов.
    bool hasRecommendedTracks = false;
    for (const PlaylistStore::Entry& entry : playlistStore.playlists()) {
        if (entry.kind == PlaylistStore::Kind::Recommendation && entry.playlist->size() > 0) {
            hasRecommendedTracks = true;
            break;
        }
    }
    const qint64 lastUpdatedMs =
        QSettings().value(QStringLiteral("recommendations/lastUpdatedMs"), 0).toLongLong();
    const qint64 elapsedMs = QDateTime::currentMSecsSinceEpoch() - lastUpdatedMs;
    if (!hasRecommendedTracks || lastUpdatedMs <= 0 || elapsedMs < 0 ||
        elapsedMs >= RecommendationService::kDefaultRefreshIntervalMs) {
        recommendations.refresh();
    } else {
        recommendations.start(
            static_cast<int>(RecommendationService::kDefaultRefreshIntervalMs - elapsedMs));
    }

    window.show();

    return app.exec();
}
