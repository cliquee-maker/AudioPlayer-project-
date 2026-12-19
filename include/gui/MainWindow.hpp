#pragma once

#include "api/ExternalDiscoveryService.hpp"
#include "gui/AdaptiveBackdrop.hpp"
#include "gui/SimulatedVisualSource.hpp"
#include "lyrics/LyricsTypes.hpp"

#include <QElapsedTimer>
#include <QList>
#include <QMainWindow>
#include <QStringList>

#include <memory>

class AudioEngine;
class ControlPanel;
class FullscreenWindow;
class LibraryPanel;
class ListenBrainzClient;
class ListeningStats;
class LyricsPanel;
class LyricsService;
class MiniPlayerWindow;
class MusicBrainzClient;
class MusicLibrary;
class Playlist;
class PlaylistStore;
class PlaylistsPanel;
class QAction;
class QEvent;
class QHideEvent;
class QLabel;
class QMenu;
class QPaintEvent;
class QPoint;
class QShowEvent;
class QStackedWidget;
class QTabBar;
class QTabWidget;
class QTimer;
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
    ~MainWindow() override;

protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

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
    void addLibraryTracksToPlaylist(const QList<int>& sourceRows);
    void applyDetailsExpanded(bool expanded);
    void showDetailsMenu(const QPoint& globalPos);

    void showLibrary();
    void showPlaylists();
    void selectThemeAction(const QString& theme);
    void setMiniMode(bool enabled);
    void setFullscreenMode(bool enabled);
    void refreshApiRecommendations();
    void onDiscoveryUpdated(const ArtistDiscoveryResult& result);
    void syncAdaptiveThemeState();
    void refreshAdaptiveCover();

    void setLyricsSyncOffset(int offsetMs);
    void adjustLyricsSyncOffset(int deltaMs);
    void updateLyricsSyncActions();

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
    QAction* miniModeAction_ = nullptr;
    QAction* fullscreenModeAction_ = nullptr;
    QAction* nextEffectAction_ = nullptr;
    QAction* equalizerAction_ = nullptr;

    QMenu* lyricsSyncMenu_ = nullptr;
    QAction* lyricsOffsetInfoAction_ = nullptr;
    QAction* lyricsEarlierAction_ = nullptr;
    QAction* lyricsLaterAction_ = nullptr;
    QAction* lyricsOffsetDialogAction_ = nullptr;
    QAction* lyricsResetOffsetAction_ = nullptr;
    int lyricsSyncOffsetMs_ = 0;

    QMenu* personalizationMenu_ = nullptr;
    QAction* dialAction_ = nullptr;
    QAction* sliderAction_ = nullptr;
    QAction* staticCoverAction_ = nullptr;
    QAction* vinylCoverAction_ = nullptr;
    QMenu* themeMenu_ = nullptr;
    QAction* themeSystemAction_ = nullptr;
    QAction* themeDarkAction_ = nullptr;
    QAction* themeLightAction_ = nullptr;
    QAction* themeAdaptiveAction_ = nullptr;
    QAction* themeCustomAction_ = nullptr;
    QMenu* languageMenu_ = nullptr;

    QMenu* helpMenu_ = nullptr;
    QAction* aboutAction_ = nullptr;

    std::unique_ptr<MiniPlayerWindow> miniPlayer_;
    std::unique_ptr<FullscreenWindow> fullscreenPlayer_;

    AdaptiveBackdrop adaptiveBackdrop_{true};
    QTimer* adaptiveBgTimer_ = nullptr;
    QElapsedTimer adaptiveBgClock_;

    enum class LyricsState { Empty, Loading, Result };
    LyricsState lyricsState_ = LyricsState::Empty;
    LyricsResult lastLyricsResult_;

    bool apiLoaded_ = false;
    bool hasDiscoveryResult_ = false;
    ArtistDiscoveryResult lastDiscoveryResult_;
    QStringList lastPushedExternalArtists_;
};
