#include "gui/MainWindow.hpp"

#include "api/ListenBrainzClient.hpp"
#include "api/MusicBrainzClient.hpp"
#include "audio/AudioEngine.hpp"
#include "gui/AppTranslator.hpp"
#include "gui/ControlPanel.hpp"
#include "gui/DiscoveryFormatter.hpp"
#include "gui/LibraryPanel.hpp"
#include "gui/LyricsPanel.hpp"
#ifdef AUDIOPLAYER_HAS_MPRIS
#include "gui/MprisController.hpp"
#endif
#include "gui/PlaylistsPanel.hpp"
#include "gui/QueuePanel.hpp"
#include "gui/RecommendationsPanel.hpp"
#include "gui/TrackInfoPanel.hpp"
#include "gui/Visualizer.hpp"
#include "library/MusicLibrary.hpp"
#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"
#include "library/Track.hpp"
#include "lyrics/LyricsService.hpp"
#include "lyrics/LyricsTypes.hpp"
#include "recommend/RecommendationService.hpp"
#include "stats/ListeningStats.hpp"

#include <QAction>
#include <QActionGroup>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSpacerItem>
#include <QStackedWidget>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

#include <vector>

MainWindow::MainWindow(AudioEngine& engine, MusicLibrary& library, Playlist& playlist,
                       PlaylistStore& store, ListeningStats& stats,
                       LyricsService* lyrics, MusicBrainzClient* musicBrainz,
                       ListenBrainzClient* listenBrainz,
                       RecommendationService* recommendations, QWidget* parent)
    : QMainWindow(parent),
      engine_(engine),
      library_(library),
      playlist_(playlist),
      store_(store),
      stats_(stats),
      lyrics_(lyrics),
      musicBrainz_(musicBrainz),
      listenBrainz_(listenBrainz),
      recommendations_(recommendations),
      visualSource_(engine) {
    if (musicBrainz_ != nullptr) {
        discovery_ = new ExternalDiscoveryService(musicBrainz_, listenBrainz_, this);
        connect(discovery_, &ExternalDiscoveryService::updated, this,
                &MainWindow::onDiscoveryUpdated);
    }

    setupLayout();
    setupMenus();
    setupConnections();
    openTrackAt(playlist_.currentIndex());

    setWindowTitle(QStringLiteral("LOCAL AUDIO PLAYER"));
    resize(760, 560);
    retranslateUi();
}

void MainWindow::setupLayout() {
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(10);

    visualizer_ = new Visualizer(&visualSource_, central);
    control_ = new ControlPanel(engine_, playlist_, central, visualizer_);
    control_->setEffectName(visualizer_->modeName());

    libraryPanel_ = new LibraryPanel(library_, central);
    recommendationsPanel_ = new RecommendationsPanel(store_, central);
    playlistsPanel_ = new PlaylistsPanel(store_, central);
    contentStack_ = new QStackedWidget(central);
    contentStack_->addWidget(libraryPanel_);
    contentStack_->addWidget(recommendationsPanel_);
    contentStack_->addWidget(playlistsPanel_);

    // Правая колонка фиксированной ширины: текст переносится внутри поля,
    // а не расширяет его.
    auto* infoBox = new QWidget(central);
    infoBox->setFixedWidth(260);
    auto* infoColumn = new QVBoxLayout(infoBox);
    infoColumn->setContentsMargins(0, 0, 0, 0);
    infoColumn->setSpacing(8);
    trackInfo_ = new TrackInfoPanel(playlist_, infoBox);
    infoColumn->addWidget(trackInfo_, 0);

    detailsPlaceholder_ = new QLabel(infoBox);
    detailsPlaceholder_->setStyleSheet(QStringLiteral("color: gray;"));
    detailsPlaceholder_->setContextMenuPolicy(Qt::CustomContextMenu);

    detailTabs_ = new QTabWidget(infoBox);
    detailTabs_->setDocumentMode(true);
    lyricsPanel_ = new LyricsPanel(detailTabs_);
    queuePanel_ = new QueuePanel(playlist_, detailTabs_);
    detailTabs_->addTab(lyricsPanel_, QString());
    detailTabs_->addTab(queuePanel_, QString());

    detailTabBar_ = detailTabs_->tabBar();
    detailTabBar_->setContextMenuPolicy(Qt::CustomContextMenu);
    detailTabs_->setContextMenuPolicy(Qt::CustomContextMenu);

    infoColumn->addWidget(detailsPlaceholder_, 0);
    infoColumn->addWidget(detailTabs_, 1);
    infoColumn->addSpacerItem(
        new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

    detailsPlaceholder_->setVisible(false);
    detailTabs_->setVisible(true);
    detailsMenu_ = new QMenu(this);
    detailsToggleAction_ = detailsMenu_->addAction(QString());

    const QSettings settings;
    trackInfo_->setVinylCover(
        settings.value(QStringLiteral("personalization/vinylCover"), false).toBool());
    trackInfo_->setSpinning(engine_.isPlaying());

    auto* topRow = new QHBoxLayout;
    topRow->setSpacing(10);
    topRow->addWidget(contentStack_, 1);
    topRow->addWidget(infoBox, 0);

    layout->addLayout(topRow, 1);
    layout->addWidget(control_);
    setCentralWidget(central);
}

void MainWindow::setupMenus() {
    QSettings settings;

    musicMenu_ = menuBar()->addMenu(QString());
    openFileAction_ = musicMenu_->addAction(QString());
    openFileAction_->setIcon(style()->standardIcon(QStyle::SP_FileIcon));
    openFileAction_->setShortcut(QKeySequence(QStringLiteral("Ctrl+O")));

    musicMenu_->addSeparator();

    prevAction_ = musicMenu_->addAction(QString());
    prevAction_->setIcon(style()->standardIcon(QStyle::SP_MediaSkipBackward));
    prevAction_->setShortcuts(
        {QKeySequence(QStringLiteral("F5")), QKeySequence(Qt::Key_MediaPrevious)});

    playAction_ = musicMenu_->addAction(QString());
    playAction_->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    playAction_->setShortcuts(
        {QKeySequence(QStringLiteral("F6")),
         QKeySequence(Qt::Key_MediaTogglePlayPause)});

    stopAction_ = musicMenu_->addAction(QString());
    stopAction_->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
    stopAction_->setShortcuts(
        {QKeySequence(QStringLiteral("F7")), QKeySequence(Qt::Key_MediaStop)});

    nextAction_ = musicMenu_->addAction(QString());
    nextAction_->setIcon(style()->standardIcon(QStyle::SP_MediaSkipForward));
    nextAction_->setShortcuts(
        {QKeySequence(QStringLiteral("F8")), QKeySequence(Qt::Key_MediaNext)});

    musicMenu_->addSeparator();

    muteAction_ = musicMenu_->addAction(QString());
    muteAction_->setIcon(style()->standardIcon(QStyle::SP_MediaVolumeMuted));
    muteAction_->setShortcut(QKeySequence(QStringLiteral("Ctrl+M")));
    muteAction_->setCheckable(true);

    favoriteAction_ = musicMenu_->addAction(QString());
    favoriteAction_->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    favoriteAction_->setEnabled(false);

    musicMenu_->addSeparator();

    quitAction_ = musicMenu_->addAction(QString());
    quitAction_->setIcon(style()->standardIcon(QStyle::SP_DialogCloseButton));
    quitAction_->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));

    playlistMenu_ = menuBar()->addMenu(QString());
    openFolderAction_ = playlistMenu_->addAction(QString());
    openFolderAction_->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
    playlistMenu_->addSeparator();
    clearPlaylistAction_ = playlistMenu_->addAction(QString());
    playlistMenu_->addSeparator();
    myPlaylistsAction_ = playlistMenu_->addAction(QString());
    newPlaylistAction_ = playlistMenu_->addAction(QString());

    serviceMenu_ = menuBar()->addMenu(QString());
    recommendationsAction_ = serviceMenu_->addAction(QString());
    recommendationsAction_->setIcon(style()->standardIcon(QStyle::SP_DirIcon));
    recommendationsAction_->setCheckable(true);
    recommendationsAction_->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));

    serviceMenu_->addSeparator();
    nextEffectAction_ = serviceMenu_->addAction(QString());
    equalizerAction_ = serviceMenu_->addAction(QString());
    equalizerAction_->setIcon(style()->standardIcon(QStyle::SP_MediaVolume));

    personalizationMenu_ = menuBar()->addMenu(QString());
    auto* volumeStyleGroup = new QActionGroup(this);
    volumeStyleGroup->setExclusive(true);
    dialAction_ = personalizationMenu_->addAction(QString());
    dialAction_->setCheckable(true);
    sliderAction_ = personalizationMenu_->addAction(QString());
    sliderAction_->setCheckable(true);
    volumeStyleGroup->addAction(dialAction_);
    volumeStyleGroup->addAction(sliderAction_);

    const bool useDial =
        settings.value(QStringLiteral("personalization/volumeDial"), false).toBool();
    (useDial ? dialAction_ : sliderAction_)->setChecked(true);
    control_->setVolumeControlStyle(useDial);
    connect(volumeStyleGroup, &QActionGroup::triggered, this,
            [this](QAction* action) {
                const bool dial = (action == dialAction_);
                control_->setVolumeControlStyle(dial);
                QSettings().setValue(QStringLiteral("personalization/volumeDial"), dial);
            });

    personalizationMenu_->addSeparator();
    auto* coverStyleGroup = new QActionGroup(this);
    coverStyleGroup->setExclusive(true);
    staticCoverAction_ = personalizationMenu_->addAction(QString());
    staticCoverAction_->setCheckable(true);
    vinylCoverAction_ = personalizationMenu_->addAction(QString());
    vinylCoverAction_->setCheckable(true);
    coverStyleGroup->addAction(staticCoverAction_);
    coverStyleGroup->addAction(vinylCoverAction_);

    const bool useVinylCover =
        settings.value(QStringLiteral("personalization/vinylCover"), false).toBool();
    (useVinylCover ? vinylCoverAction_ : staticCoverAction_)->setChecked(true);
    connect(coverStyleGroup, &QActionGroup::triggered, this,
            [this](QAction* action) {
                const bool vinyl = (action == vinylCoverAction_);
                if (trackInfo_ != nullptr) trackInfo_->setVinylCover(vinyl);
                QSettings().setValue(QStringLiteral("personalization/vinylCover"), vinyl);
            });

    personalizationMenu_->addSeparator();
    languageMenu_ = personalizationMenu_->addMenu(QString());
    auto* languageGroup = new QActionGroup(this);
    languageGroup->setExclusive(true);
    auto* ruAction = languageMenu_->addAction(QStringLiteral("Русский"));
    ruAction->setObjectName(QStringLiteral("languageRuAction"));
    ruAction->setCheckable(true);
    auto* enAction = languageMenu_->addAction(QStringLiteral("English"));
    enAction->setObjectName(QStringLiteral("languageEnAction"));
    enAction->setCheckable(true);
    languageGroup->addAction(ruAction);
    languageGroup->addAction(enAction);

    const QString lang =
        settings.value(QStringLiteral("personalization/language"), QStringLiteral("ru"))
            .toString();
    (lang.compare(QStringLiteral("en"), Qt::CaseInsensitive) == 0 ? enAction : ruAction)
        ->setChecked(true);
    AppTranslator::apply(lang);
    connect(languageGroup, &QActionGroup::triggered, this,
            [enAction](QAction* action) {
                const QString chosen =
                    action == enAction ? QStringLiteral("en") : QStringLiteral("ru");
                QSettings().setValue(QStringLiteral("personalization/language"), chosen);
                AppTranslator::apply(chosen);
            });

    helpMenu_ = menuBar()->addMenu(QString());
    aboutAction_ = helpMenu_->addAction(QString());
}

void MainWindow::setupConnections() {
    connect(openFileAction_, &QAction::triggered, this, &MainWindow::openAudioFileDialog);
    connect(prevAction_, &QAction::triggered, control_, &ControlPanel::prev);
    connect(playAction_, &QAction::triggered, this, [this] {
        if (engine_.isPlaying()) {
            engine_.pause();
        } else {
            engine_.play();
        }
    });
    connect(&engine_, &AudioEngine::stateChanged, playAction_, [this](bool playing) {
        playAction_->setText(playing ? tr("Пауза") : tr("Играть"));
        playAction_->setIcon(style()->standardIcon(
            playing ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
    });
    connect(stopAction_, &QAction::triggered, &engine_, &AudioEngine::stop);
    connect(nextAction_, &QAction::triggered, control_, &ControlPanel::next);

    auto* mediaPlayShortcut = new QShortcut(QKeySequence(Qt::Key_MediaPlay), this);
    connect(mediaPlayShortcut, &QShortcut::activated, this, [this] {
        if (playlist_.currentIndex() < 0 && playlist_.size() > 0) {
            playlist_.setCurrentIndex(0);
        }
        engine_.play();
    });
    auto* mediaPauseShortcut = new QShortcut(QKeySequence(Qt::Key_MediaPause), this);
    connect(mediaPauseShortcut, &QShortcut::activated, &engine_, &AudioEngine::pause);

    connect(muteAction_, &QAction::toggled, control_, &ControlPanel::setMuted);
    connect(quitAction_, &QAction::triggered, this, &QWidget::close);

    connect(openFolderAction_, &QAction::triggered, libraryPanel_, &LibraryPanel::chooseFolder);
    connect(clearPlaylistAction_, &QAction::triggered, &playlist_, &Playlist::clear);
    connect(myPlaylistsAction_, &QAction::triggered, this, &MainWindow::showPlaylists);
    connect(newPlaylistAction_, &QAction::triggered, this, [this] {
        showPlaylists();
        playlistsPanel_->createPlaylist();
    });

    connect(recommendationsAction_, &QAction::toggled, this, [this](bool show) {
        contentStack_->setCurrentWidget(show ? static_cast<QWidget*>(recommendationsPanel_)
                                             : static_cast<QWidget*>(libraryPanel_));
        if (show && !apiLoaded_) refreshApiRecommendations();
    });
    connect(recommendationsPanel_, &RecommendationsPanel::apiRefreshRequested, this,
            &MainWindow::refreshApiRecommendations);
    connect(recommendationsPanel_, &RecommendationsPanel::backRequested, this,
            &MainWindow::showLibrary);
    connect(playlistsPanel_, &PlaylistsPanel::backRequested, this, &MainWindow::showLibrary);
    connect(nextEffectAction_, &QAction::triggered, visualizer_, &Visualizer::cycleMode);
    connect(equalizerAction_, &QAction::triggered, this, [this] {
        QMessageBox::information(this, tr("Эквалайзер"),
                                 tr("Эквалайзер пока не реализован."));
    });
    connect(aboutAction_, &QAction::triggered, this, [this] {
        QMessageBox::about(this, tr("О программе"),
                           tr("<b>LOCAL AUDIO PLAYER</b><br>"
                              "Локальный аудиоплеер с библиотекой, плейлистами "
                              "и визуализацией."));
    });

    connect(detailsPlaceholder_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                showDetailsMenu(detailsPlaceholder_->mapToGlobal(pos));
            });
    connect(detailTabBar_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                showDetailsMenu(detailTabBar_->mapToGlobal(pos));
            });
    connect(detailTabs_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                showDetailsMenu(detailTabs_->mapToGlobal(pos));
            });
    connect(lyricsPanel_, &LyricsPanel::collapseRequested, this,
            [this] { applyDetailsExpanded(false); });
    connect(queuePanel_, &QueuePanel::collapseRequested, this,
            [this] { applyDetailsExpanded(false); });

    connect(&engine_, &AudioEngine::stateChanged, trackInfo_, [this](bool playing) {
        trackInfo_->setSpinning(playing);
    });
    connect(&engine_, &AudioEngine::positionChanged, lyricsPanel_,
            &LyricsPanel::setPositionMs);
    connect(lyricsPanel_, &LyricsPanel::seekRequested, &engine_, &AudioEngine::seek);
    connect(&playlist_, &Playlist::currentChanged, this, [this](int index) {
        lyricsPanel_->setPositionMs(0);
        openTrackAt(index);
    });
    connect(queuePanel_, &QueuePanel::playRequested, this, [this](int index) {
        if (index < 0 || index >= playlist_.size()) return;
        playlist_.setCurrentIndex(index);
        engine_.play();
    });
    connect(playlistsPanel_, &PlaylistsPanel::playRequested, this,
            [this](const QString& name) { playStoredPlaylist(name, 0); });
    connect(recommendationsPanel_, &RecommendationsPanel::playRequested, this,
            [this](const QString& name) { playStoredPlaylist(name, 0); });
    connect(recommendationsPanel_, &RecommendationsPanel::trackPlayRequested, this,
            &MainWindow::playStoredPlaylist);

    connect(libraryPanel_, &LibraryPanel::trackPlaylistRequested, this,
            &MainWindow::addLibraryTrackToPlaylist);
    connect(libraryPanel_, &LibraryPanel::trackQueued, this, [this](int sourceRow) {
        const auto& tracks = library_.tracks();
        if (sourceRow < 0 || sourceRow >= static_cast<int>(tracks.size())) return;
        appendTrackToQueue(tracks[static_cast<std::size_t>(sourceRow)]);
    });

    const auto queuePlaylistTrack = [this](const QString& name, int trackIndex) {
        const PlaylistStore::Entry* entry = store_.find(name);
        if (entry == nullptr || trackIndex < 0 || trackIndex >= entry->playlist->size()) {
            return;
        }
        appendTrackToQueue(entry->playlist->at(trackIndex));
    };
    connect(playlistsPanel_, &PlaylistsPanel::trackQueueRequested, this, queuePlaylistTrack);
    connect(recommendationsPanel_, &RecommendationsPanel::trackQueueRequested, this,
            queuePlaylistTrack);

    connect(control_, &ControlPanel::nextEffectRequested, visualizer_,
            &Visualizer::cycleMode);
    connect(visualizer_, &Visualizer::modeChanged, control_, [this] {
        control_->setEffectName(visualizer_->modeName());
    });
    connect(libraryPanel_, &LibraryPanel::trackActivated, this, [this](int index) {
        const std::vector<Track> tracks = libraryPanel_->tracksFrom(index);
        if (tracks.empty()) return;
        engine_.stop();
        playlist_.replaceTracks(tracks);
        engine_.play();
    });

#ifdef AUDIOPLAYER_HAS_MPRIS
    auto* mpris = new MprisController(engine_, playlist_, this);
    connect(mpris, &MprisController::nextRequested, control_, &ControlPanel::next);
    connect(mpris, &MprisController::previousRequested, control_, &ControlPanel::prev);
    connect(mpris, &MprisController::raiseRequested, this, [this] {
        show();
        raise();
        activateWindow();
    });
    connect(mpris, &MprisController::quitRequested, this, &QWidget::close);
    mpris->registerOnSessionBus();
#endif

    if (lyrics_ != nullptr) {
        connect(lyrics_, &LyricsService::lyricsLoading, lyricsPanel_,
                [this](const std::filesystem::path&) { lyricsPanel_->showLoading(); });
        connect(lyrics_, &LyricsService::lyricsReady, lyricsPanel_,
                [this](const std::filesystem::path&, const LyricsResult& result) {
                    lyricsPanel_->showLyrics(result);
                });
        connect(&playlist_, &Playlist::currentChanged, this, [this](int index) {
            if (index >= 0 && index < playlist_.size()) {
                lyrics_->request(playlist_.at(index));
            } else {
                lyrics_->cancel();
                lyricsPanel_->clear();
            }
        });
        if (const Track* current = playlist_.current()) lyrics_->request(*current);
    }
}

void MainWindow::retranslateUi() {
    musicMenu_->setTitle(tr("Музыка"));
    openFileAction_->setText(tr("Открыть файл…"));
    prevAction_->setText(tr("Предыдущий трек"));
    playAction_->setText(engine_.isPlaying() ? tr("Пауза") : tr("Играть"));
    stopAction_->setText(tr("Стоп"));
    nextAction_->setText(tr("Следующий трек"));
    muteAction_->setText(tr("Приглушить звук"));
    favoriteAction_->setText(tr("В любимые"));
    quitAction_->setText(tr("Выход"));

    playlistMenu_->setTitle(tr("Плейлист"));
    openFolderAction_->setText(tr("Открыть папку…"));
    clearPlaylistAction_->setText(tr("Очистить очередь"));
    myPlaylistsAction_->setText(tr("Мои плейлисты"));
    newPlaylistAction_->setText(tr("Создать плейлист…"));

    serviceMenu_->setTitle(tr("Сервис"));
    recommendationsAction_->setText(tr("Рекомендации"));
    nextEffectAction_->setText(tr("Следующий эффект визуализации"));
    equalizerAction_->setText(tr("Эквалайзер…"));

    personalizationMenu_->setTitle(tr("Персонализация"));
    dialAction_->setText(tr("Круглая ручка громкости"));
    sliderAction_->setText(tr("Обычный ползунок громкости"));
    staticCoverAction_->setText(tr("Обычная обложка"));
    vinylCoverAction_->setText(tr("Крутящийся винил (обложка)"));
    languageMenu_->setTitle(tr("Язык"));

    helpMenu_->setTitle(tr("Справка"));
    aboutAction_->setText(tr("О программе"));

    detailsPlaceholder_->setText(QStringLiteral("▸  ") + tr("Текст песни / Очередь"));
    detailsPlaceholder_->setToolTip(tr("ПКМ — развернуть"));
    detailTabs_->setTabText(0, tr("Текст песни"));
    detailTabs_->setTabText(1, tr("Очередь"));
    detailTabBar_->setToolTip(tr("ПКМ — свернуть"));
    detailsToggleAction_->setText(detailTabs_->isVisible() ? tr("Свернуть")
                                                           : tr("Развернуть"));
    control_->setEffectName(visualizer_->modeName());
    if (hasDiscoveryResult_ && recommendationsPanel_ != nullptr) {
        recommendationsPanel_->setApiText(
            formatApiRecommendations(lastDiscoveryResult_, library_.tracks()));
    }
}

void MainWindow::openTrackAt(int index) {
    if (index < 0 || index >= playlist_.size()) {
        engine_.stop();
        return;
    }
    const Track& track = playlist_.at(index);
    if (engine_.open(track.path)) {
        visualSource_.setTrack(track.path);
        return;
    }
    QMessageBox::warning(
        this, tr("Воспроизведение"),
        tr("Не удалось открыть файл:\n%1")
            .arg(QString::fromStdString(track.path.string())));
    playlist_.setCurrentIndex(-1);
}

void MainWindow::openAudioFileDialog() {
    const QSettings settings;
    const QString start =
        settings.value(QStringLiteral("library/folder"), QDir::homePath()).toString();
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Открыть аудиофайл"), start,
        tr("Аудиофайлы (*.mp3 *.wav *.ogg *.flac);;Все файлы (*)"));
    if (file.isEmpty()) return;

    const auto path = std::filesystem::u8path(file.toStdString());
    int index = -1;
    for (int i = 0; i < playlist_.size(); ++i) {
        if (playlist_.at(i).path == path) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        Track track;
        bool found = false;
        for (const Track& known : library_.tracks()) {
            if (known.path == path) {
                track = known;
                found = true;
                break;
            }
        }
        if (!found) {
            track.path = path;
            track.title = QFileInfo(file).completeBaseName();
        }
        playlist_.add(track);
        index = playlist_.size() - 1;
    }
    playlist_.setCurrentIndex(index);
    engine_.play();
}

void MainWindow::playStoredPlaylist(const QString& name, int startIndex) {
    const PlaylistStore::Entry* entry = store_.find(name);
    if (entry == nullptr || startIndex < 0 || startIndex >= entry->playlist->size()) {
        return;
    }
    std::vector<Track> tracks;
    tracks.reserve(static_cast<std::size_t>(entry->playlist->size() - startIndex));
    for (int i = startIndex; i < entry->playlist->size(); ++i) {
        tracks.push_back(entry->playlist->at(i));
    }
    engine_.stop();
    playlist_.replaceTracks(tracks);
    if (playlist_.size() > 0) engine_.play();
}

void MainWindow::appendTrackToQueue(const Track& track) {
    playlist_.add(track);
    if (playlist_.currentIndex() < 0) playlist_.setCurrentIndex(0);
}

void MainWindow::addLibraryTrackToPlaylist(int sourceRow) {
    const auto& tracks = library_.tracks();
    if (sourceRow < 0 || sourceRow >= static_cast<int>(tracks.size())) return;

    QStringList names;
    for (const PlaylistStore::Entry& entry : store_.playlists()) {
        if (entry.kind == PlaylistStore::Kind::User) names << entry.name;
    }
    if (names.isEmpty()) {
        QMessageBox::information(this, tr("Добавить в плейлист"),
                                 tr("Сначала создайте плейлист."));
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getItem(this, tr("Добавить в плейлист"),
                                               tr("Плейлист:"), names, 0, false, &ok);
    if (!ok) return;
    store_.addTrack(name, tracks[static_cast<std::size_t>(sourceRow)]);
}

void MainWindow::applyDetailsExpanded(bool expanded) {
    detailTabs_->setVisible(expanded);
    detailsPlaceholder_->setVisible(!expanded);
}

void MainWindow::showDetailsMenu(const QPoint& globalPos) {
    const bool expanded = detailTabs_->isVisible();
    detailsToggleAction_->setText(expanded ? tr("Свернуть") : tr("Развернуть"));
    if (detailsMenu_->exec(globalPos) != detailsToggleAction_) return;
    applyDetailsExpanded(!expanded);
}

void MainWindow::showLibrary() {
    recommendationsAction_->setChecked(false);
    contentStack_->setCurrentWidget(libraryPanel_);
}

void MainWindow::showPlaylists() {
    recommendationsAction_->setChecked(false);
    contentStack_->setCurrentWidget(playlistsPanel_);
}

void MainWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
    QMainWindow::changeEvent(event);
}

void MainWindow::refreshApiRecommendations() {
    if (discovery_ == nullptr || recommendationsPanel_ == nullptr) return;

    QString seedArtist;
    auto top30 = stats_.topArtists(ListeningStats::Period::Last30Days, 1);
    if (!top30.isEmpty()) seedArtist = top30.first().artist.trimmed();
    if (seedArtist.isEmpty()) {
        auto topAll = stats_.topArtists(ListeningStats::Period::AllTime, 1);
        if (!topAll.isEmpty()) seedArtist = topAll.first().artist.trimmed();
    }
    if (seedArtist.isEmpty()) {
        for (const Track& track : library_.tracks()) {
            const QString artist = track.artist.trimmed();
            if (!artist.isEmpty()) {
                seedArtist = artist;
                break;
            }
        }
    }
    if (seedArtist.isEmpty()) {
        hasDiscoveryResult_ = false;
        recommendationsPanel_->setApiText(
            tr("Добавьте треки с тегом исполнителя, чтобы загрузить "
               "рекомендации из MusicBrainz."));
        return;
    }

    apiLoaded_ = true;
    discovery_->fetch(seedArtist);
}

void MainWindow::onDiscoveryUpdated(const ArtistDiscoveryResult& result) {
    if (recommendationsPanel_ == nullptr) return;
    lastDiscoveryResult_ = result;
    hasDiscoveryResult_ = true;
    recommendationsPanel_->setApiText(
        formatApiRecommendations(result, library_.tracks()));

    if (recommendations_ != nullptr && result.seedFound) {
        QStringList related = result.allRelatedArtistNames();
        related.sort(Qt::CaseInsensitive);
        if (!related.isEmpty() && related != lastPushedExternalArtists_) {
            lastPushedExternalArtists_ = related;
            QHash<QString, QStringList> map;
            const QString seedName = result.seedArtist.name.trimmed();
            if (!seedName.isEmpty()) map.insert(seedName, related);
            const QString queryName = result.queryArtist.trimmed();
            if (!queryName.isEmpty() &&
                queryName.compare(seedName, Qt::CaseInsensitive) != 0) {
                map.insert(queryName, related);
            }
            recommendations_->setExternalSimilarArtists(map);
            recommendations_->refresh();
        }
    }
}
