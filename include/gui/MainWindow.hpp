#pragma once

#include "api/ExternalDiscoveryService.hpp"
#include "gui/SimulatedVisualSource.hpp"

#include <QMainWindow>
#include <QStringList>

class AudioEngine;
class ControlPanel;
class LibraryPanel;
class ListenBrainzClient;
class ListeningStats;
class LyricsPanel;
class LyricsService;
class MusicBrainzClient;
class MusicLibrary;
class Playlist;
class PlaylistStore;
class PlaylistsPanel;
class QAction;
class QEvent;
class QLabel;
class QMenu;
class QPoint;
class QStackedWidget;
class QTabBar;
class QTabWidget;
class QueuePanel;
class RecommendationService;
class RecommendationsPanel;
class Track;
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
    void setupLayout();
    void setupMenus();
    void setupConnections();
    void retranslateUi();

    void openTrackAt(int index);
    void openAudioFileDialog();
    void playStoredPlaylist(const QString& name, int startIndex);
    void appendTrackToQueue(const Track& track);
    void addLibraryTrackToPlaylist(int sourceRow);
    void applyDetailsExpanded(bool expanded);
    void showDetailsMenu(const QPoint& globalPos);

    void showLibrary();
    void showPlaylists();
    void refreshApiRecommendations();
    void onDiscoveryUpdated(const ArtistDiscoveryResult& result);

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

    QStackedWidget* contentStack_ = nullptr;
    LibraryPanel* libraryPanel_ = nullptr;
    RecommendationsPanel* recommendationsPanel_ = nullptr;
    PlaylistsPanel* playlistsPanel_ = nullptr;
    ControlPanel* control_ = nullptr;
    Visualizer* visualizer_ = nullptr;
    TrackInfoPanel* trackInfo_ = nullptr;
    LyricsPanel* lyricsPanel_ = nullptr;
    QueuePanel* queuePanel_ = nullptr;
    QLabel* detailsPlaceholder_ = nullptr;
    QTabWidget* detailTabs_ = nullptr;
    QTabBar* detailTabBar_ = nullptr;
    QMenu* detailsMenu_ = nullptr;
    QAction* detailsToggleAction_ = nullptr;

    QMenu* musicMenu_ = nullptr;
    QAction* openFileAction_ = nullptr;
    QAction* prevAction_ = nullptr;
    QAction* playAction_ = nullptr;
    QAction* stopAction_ = nullptr;
    QAction* nextAction_ = nullptr;
    QAction* muteAction_ = nullptr;
    QAction* favoriteAction_ = nullptr;
    QAction* quitAction_ = nullptr;

    QMenu* playlistMenu_ = nullptr;
    QAction* openFolderAction_ = nullptr;
    QAction* clearPlaylistAction_ = nullptr;
    QAction* myPlaylistsAction_ = nullptr;
    QAction* newPlaylistAction_ = nullptr;

    QMenu* serviceMenu_ = nullptr;
    QAction* recommendationsAction_ = nullptr;
    QAction* nextEffectAction_ = nullptr;
    QAction* equalizerAction_ = nullptr;

    QMenu* personalizationMenu_ = nullptr;
    QAction* dialAction_ = nullptr;
    QAction* sliderAction_ = nullptr;
    QAction* staticCoverAction_ = nullptr;
    QAction* vinylCoverAction_ = nullptr;
    QMenu* languageMenu_ = nullptr;

    QMenu* helpMenu_ = nullptr;
    QAction* aboutAction_ = nullptr;

    bool apiLoaded_ = false;
    bool hasDiscoveryResult_ = false;
    ArtistDiscoveryResult lastDiscoveryResult_;
    QStringList lastPushedExternalArtists_;
};
