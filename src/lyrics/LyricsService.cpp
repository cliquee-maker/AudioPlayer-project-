#include "lyrics/LyricsService.hpp"

#include "stats/StatsDatabase.hpp"

#include <QDateTime>

namespace {

constexpr int kCleanupIntervalMs = 24 * 60 * 60 * 1000;

}  // namespace

LyricsService::LyricsService(QObject* parent)
    : LyricsService(pathFromDb(StatsDatabase::defaultPath()), parent) {}

LyricsService::LyricsService(const std::filesystem::path& dbFile, QObject* parent)
    : QObject(parent), cache_(dbFile) {
    connect(&client_, &LrclibClient::finished,
            this, &LyricsService::onClientFinished);

    // Просроченные записи чистим при старте и раз в сутки, без блокировки UI.
    cache_.removeExpired();
    cleanupTimer_.setInterval(kCleanupIntervalMs);
    connect(&cleanupTimer_, &QTimer::timeout,
            this, &LyricsService::cleanupExpired);
    cleanupTimer_.start();
}

LyricsService::~LyricsService() = default;

void LyricsService::setNetworkEnabled(bool enabled) {
    client_.setNetworkEnabled(enabled);
    if (!enabled) {
        inFlightKey_.clear();
    }
}

bool LyricsService::networkEnabled() const {
    return client_.networkEnabled();
}

LyricsCache& LyricsService::cache() {
    return cache_;
}

LrclibClient& LyricsService::client() {
    return client_;
}

void LyricsService::request(const Track& track) {
    if (track.path.empty()) {
        cancel();
        return;
    }

    const QString key = lyricsCacheKey(track);
    const bool sameInFlight = !key.isEmpty() && inFlightKey_ == key;

    currentPath_ = track.path;
    currentTrack_ = track;
    currentKey_ = key;
    emit lyricsLoading(currentPath_);

    // Кэш — до любых сетевых решений, включая выключенную сеть.
    if (const std::optional<LyricsResult> cached = cache_.find(key)) {
        inFlightKey_.clear();
        emit lyricsReady(currentPath_, *cached);
        return;
    }

    if (!client_.networkEnabled()) {
        inFlightKey_.clear();
        LyricsResult result;
        result.status = LyricsResult::Status::Error;
        result.provider = QStringLiteral("lrclib");
        result.error = QStringLiteral(
            "Нет соединения. Текст будет загружен позже.");
        emit lyricsReady(currentPath_, result);
        return;
    }

    // Тот же трек уже запрашивается — не дублируем запрос.
    if (sameInFlight) return;

    inFlightKey_ = key;
    client_.cancel();
    client_.request(track);
}

void LyricsService::cancel() {
    currentPath_.clear();
    currentKey_.clear();
    inFlightKey_.clear();
    client_.cancel();
}

void LyricsService::onClientFinished(const QString& cacheKey,
                                     const LyricsResult& result) {
    // Пока шёл запрос, пользователь мог переключить трек.
    if (cacheKey != currentKey_) return;

    inFlightKey_.clear();
    if (result.status != LyricsResult::Status::Error) {
        cache_.store(cacheKey, currentTrack_, result);
    }
    emit lyricsReady(currentPath_, result);
}

void LyricsService::cleanupExpired() {
    cache_.removeExpired();
}
