#include "recommend/RecommendationService.hpp"

#include "library/MusicLibrary.hpp"
#include "stats/ListeningStats.hpp"

#include <algorithm>

RecommendationService::RecommendationService(MusicLibrary& library,
                                             ListeningStats& stats,
                                             QObject* parent)
    : QObject(parent), engine_(library, stats) {
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &RecommendationService::rebuild);
}

QList<RecommendationShelf> RecommendationService::shelves() const {
    return shelves_;
}

void RecommendationService::setCurrentTrack(const std::filesystem::path& path) {
    engine_.setCurrentTrack(path);
}

void RecommendationService::setExternalSimilarArtists(
    const QHash<QString, QStringList>& similar) {
    engine_.setExternalSimilarArtists(similar);
}

void RecommendationService::setRefreshInterval(int ms) {
    refreshIntervalMs_ = std::max(1, ms);
    if (timer_.isActive()) timer_.start(refreshIntervalMs_);
}

int RecommendationService::refreshInterval() const {
    return refreshIntervalMs_;
}

void RecommendationService::start(int initialDelayMs) {
    timer_.start(initialDelayMs >= 0 ? initialDelayMs : refreshIntervalMs_);
}

void RecommendationService::stop() {
    timer_.stop();
}

void RecommendationService::refresh() {
    timer_.stop();
    rebuild();
}

void RecommendationService::rebuild() {
    shelves_ = engine_.build();
    timer_.start(refreshIntervalMs_);
    emit shelvesChanged();
}
