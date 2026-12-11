#pragma once

#include "gui/SimulatedVisualSource.hpp"

#include <QMainWindow>

#include <functional>

class AudioEngine;
class ControlPanel;
class ListeningStats;
class LyricsService;
class MusicBrainzClient;
class MusicLibrary;
class Playlist;
class PlaylistStore;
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
               QWidget* parent = nullptr);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refreshApiRecommendations();

    AudioEngine& engine_;
    MusicLibrary& library_;
    Playlist& playlist_;
    PlaylistStore& store_;
    ListeningStats& stats_;
    LyricsService* lyrics_ = nullptr;
    MusicBrainzClient* musicBrainz_ = nullptr;
    SimulatedVisualSource visualSource_;
    ControlPanel* control_ = nullptr;
    Visualizer* visualizer_ = nullptr;
    TrackInfoPanel* trackInfo_ = nullptr;
    RecommendationsPanel* recommendationsPanel_ = nullptr;
    bool apiLoaded_ = false;
    std::function<void()> retranslateUi_;
};
