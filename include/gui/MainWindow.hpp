#pragma once

#include "gui/SimulatedVisualSource.hpp"

#include <QMainWindow>

class AudioEngine;
class ControlPanel;
class ListeningStats;
class MusicLibrary;
class Playlist;
class PlaylistStore;
class TrackInfoPanel;
class Visualizer;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(AudioEngine& engine, MusicLibrary& library, Playlist& playlist,
               PlaylistStore& store, ListeningStats& stats, QWidget* parent = nullptr);

private:
    AudioEngine& engine_;
    MusicLibrary& library_;
    Playlist& playlist_;
    PlaylistStore& store_;
    ListeningStats& stats_;
    SimulatedVisualSource visualSource_;
    ControlPanel* control_ = nullptr;
    Visualizer* visualizer_ = nullptr;
    TrackInfoPanel* trackInfo_ = nullptr;
};
