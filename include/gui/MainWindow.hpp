#pragma once

#include "api/ExternalDiscoveryService.hpp"
#include "gui/SimulatedVisualSource.hpp"

#include <QMainWindow>
#include <QStringList>

#include <functional>

class AudioEngine;
class ControlPanel;
class ListenBrainzClient;
class ListeningStats;
class LyricsService;
class MusicBrainzClient;
class MusicLibrary;
class Playlist;
class PlaylistStore;
class RecommendationService;
class RecommendationsPanel;
class TrackInfoPanel;
class Visualizer;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(AudioEngine& engine, MusicLibrary& library, Playlist& playlist,
               PlaylistStore& store, ListeningStats& stats,
               LyricsService* lyrics = nullptr,
               MusicBrainzClient* musicBrainz = nullptr,
               ListenBrainzClient* listenBrainz = nullptr,
               RecommendationService* recommendations = nullptr,
               QWidget* parent = nullptr);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refreshApiRecommendations();
    void onDiscoveryUpdated(const ArtistDiscoveryResult& result);
    QString formatApiRecommendations(const ArtistDiscoveryResult& result) const;

    AudioEngine& engine_;
    MusicLibrary& library_;
    Playlist& playlist_;
    PlaylistStore& store_;
    ListeningStats& stats_;
    LyricsService* lyrics_ = nullptr;
    MusicBrainzClient* musicBrainz_ = nullptr;
    ListenBrainzClient* listenBrainz_ = nullptr;
    RecommendationService* recommendations_ = nullptr;
    ExternalDiscoveryService* discovery_ = nullptr;
    SimulatedVisualSource visualSource_;
    ControlPanel* control_ = nullptr;
    Visualizer* visualizer_ = nullptr;
    TrackInfoPanel* trackInfo_ = nullptr;
    RecommendationsPanel* recommendationsPanel_ = nullptr;
    bool apiLoaded_ = false;
    bool hasDiscoveryResult_ = false;
    ArtistDiscoveryResult lastDiscoveryResult_;
    QStringList lastPushedExternalArtists_;
    std::function<void()> retranslateUi_;
};
