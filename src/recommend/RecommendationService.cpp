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

    // Один и тот же дебаунс на оба источника: массовый скан библиотеки и
    // серия recordPlay() не должны пересобирать полки на каждое событие.
    connect(&library, &MusicLibrary::libraryChanged,
            this, &RecommendationService::scheduleRebuild);
    connect(&stats, &ListeningStats::statsChanged,
            this, &RecommendationService::scheduleRebuild);
}

QList<RecommendationShelf> RecommendationService::shelves() const {
    return shelves_;
}

void RecommendationService::setCurrentTrack(const std::filesystem::path& path) {
    engine_.setCurrentTrack(path);
    scheduleRebuild();
}

void RecommendationService::setExternalSimilarArtists(
    const QHash<QString, QStringList>& similar) {
    engine_.setExternalSimilarArtists(similar);
    scheduleRebuild();
}

void RecommendationService::setDebounceInterval(int ms) {
    debounceMs_ = std::max(0, ms);
}

int RecommendationService::debounceInterval() const {
    return debounceMs_;
}

void RecommendationService::refresh() {
    timer_.stop();
    rebuild();
}

void RecommendationService::scheduleRebuild() {
    timer_.start(debounceMs_);
}

void RecommendationService::rebuild() {
    shelves_ = engine_.build();
    emit shelvesChanged();
}
