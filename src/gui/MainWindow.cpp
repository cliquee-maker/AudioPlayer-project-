#include "gui/MainWindow.hpp"

#include "api/ListenBrainzClient.hpp"
#include "api/MusicBrainzClient.hpp"
#include "audio/AudioEngine.hpp"
#include "gui/AppTranslator.hpp"
#include "gui/ControlPanel.hpp"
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
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSpacerItem>
#include <QStackedWidget>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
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
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(10);

    visualizer_ = new Visualizer(&visualSource_, central);
    control_ = new ControlPanel(engine_, playlist_, central, visualizer_);

    // Библиотека занимает пустой участок верхнего ряда (слева),
    // справа — колонка «обложка + инфо» и под ней текст песни.
    // «Рекомендации» — вторая страница того же участка: каталог песен
    // скрывается, вместо него показываются папки и текст из API.
    auto* libraryPanel = new LibraryPanel(library_, central);
    recommendationsPanel_ = new RecommendationsPanel(store_, central);
    auto* recommendationsPanel = recommendationsPanel_;
    auto* playlistsPanel = new PlaylistsPanel(store_, central);
    auto* contentStack = new QStackedWidget(central);
    contentStack->addWidget(libraryPanel);
    contentStack->addWidget(recommendationsPanel);
    contentStack->addWidget(playlistsPanel);

    // --- Меню в левом верхнем углу окна ---
    auto* musicMenu = menuBar()->addMenu(tr("Музыка"));

    auto* openFileAction = musicMenu->addAction(tr("Открыть файл…"));
    openFileAction->setIcon(style()->standardIcon(QStyle::SP_FileIcon));
    openFileAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+O")));
    connect(openFileAction, &QAction::triggered, this, [this] {
        QSettings settings;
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
    });

    musicMenu->addSeparator();

    auto* prevAction = musicMenu->addAction(tr("Предыдущий трек"));
    prevAction->setIcon(style()->standardIcon(QStyle::SP_MediaSkipBackward));
    prevAction->setShortcuts(
        {QKeySequence(QStringLiteral("F5")), QKeySequence(Qt::Key_MediaPrevious)});
    connect(prevAction, &QAction::triggered, control_, &ControlPanel::prev);

    auto* playAction = musicMenu->addAction(tr("Играть"));
    playAction->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    playAction->setShortcuts(
        {QKeySequence(QStringLiteral("F6")),
         QKeySequence(Qt::Key_MediaTogglePlayPause)});
    connect(playAction, &QAction::triggered, this, [this] {
        if (engine_.isPlaying()) {
            engine_.pause();
        } else {
            engine_.play();
        }
    });
    connect(&engine_, &AudioEngine::stateChanged, playAction, [this, playAction](bool playing) {
        playAction->setText(playing ? tr("Пауза") : tr("Играть"));
        playAction->setIcon(style()->standardIcon(
            playing ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
    });

    auto* stopAction = musicMenu->addAction(tr("Стоп"));
    stopAction->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
    stopAction->setShortcuts(
        {QKeySequence(QStringLiteral("F7")), QKeySequence(Qt::Key_MediaStop)});
    connect(stopAction, &QAction::triggered, &engine_, &AudioEngine::stop);

    auto* nextAction = musicMenu->addAction(tr("Следующий трек"));
    nextAction->setIcon(style()->standardIcon(QStyle::SP_MediaSkipForward));
    nextAction->setShortcuts(
        {QKeySequence(QStringLiteral("F8")), QKeySequence(Qt::Key_MediaNext)});
    connect(nextAction, &QAction::triggered, control_, &ControlPanel::next);

    auto* mediaPlayShortcut = new QShortcut(QKeySequence(Qt::Key_MediaPlay), this);
    connect(mediaPlayShortcut, &QShortcut::activated, this, [this] {
        if (playlist_.currentIndex() < 0 && playlist_.size() > 0) {
            playlist_.setCurrentIndex(0);
        }
        engine_.play();
    });
    auto* mediaPauseShortcut = new QShortcut(QKeySequence(Qt::Key_MediaPause), this);
    connect(mediaPauseShortcut, &QShortcut::activated, &engine_, &AudioEngine::pause);

    musicMenu->addSeparator();

    auto* muteAction = musicMenu->addAction(tr("Приглушить звук"));
    muteAction->setIcon(style()->standardIcon(QStyle::SP_MediaVolumeMuted));
    muteAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+M")));
    muteAction->setCheckable(true);
    connect(muteAction, &QAction::toggled, control_, &ControlPanel::setMuted);

    auto* favoriteAction = musicMenu->addAction(tr("В любимые"));
    favoriteAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    favoriteAction->setEnabled(false);

    musicMenu->addSeparator();

    auto* quitAction = musicMenu->addAction(tr("Выход"));
    quitAction->setIcon(style()->standardIcon(QStyle::SP_DialogCloseButton));
    quitAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    auto* playlistMenu = menuBar()->addMenu(tr("Плейлист"));
    auto* openFolderAction = playlistMenu->addAction(tr("Открыть папку…"));
    openFolderAction->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
    connect(openFolderAction, &QAction::triggered, libraryPanel, &LibraryPanel::chooseFolder);
    playlistMenu->addSeparator();
    auto* clearPlaylistAction = playlistMenu->addAction(tr("Очистить очередь"));
    connect(clearPlaylistAction, &QAction::triggered, &playlist_, &Playlist::clear);

    auto* serviceMenu = menuBar()->addMenu(tr("Сервис"));
    auto* recommendationsAction = serviceMenu->addAction(tr("Рекомендации"));
    recommendationsAction->setIcon(style()->standardIcon(QStyle::SP_DirIcon));
    recommendationsAction->setCheckable(true);
    recommendationsAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    connect(recommendationsAction, &QAction::toggled, this,
            [this, contentStack, libraryPanel, recommendationsPanel](bool show) {
                contentStack->setCurrentWidget(show ? static_cast<QWidget*>(recommendationsPanel)
                                                    : static_cast<QWidget*>(libraryPanel));
                if (show && !apiLoaded_) refreshApiRecommendations();
            });
    connect(recommendationsPanel_, &RecommendationsPanel::apiRefreshRequested, this,
            [this] { refreshApiRecommendations(); });
    const auto showLibrary = [contentStack, libraryPanel, recommendationsAction] {
        recommendationsAction->setChecked(false);  // toggled() тоже возвращает каталог
        contentStack->setCurrentWidget(libraryPanel);
    };
    connect(recommendationsPanel, &RecommendationsPanel::backRequested, recommendationsAction,
            showLibrary);
    connect(playlistsPanel, &PlaylistsPanel::backRequested, recommendationsAction, showLibrary);

    // Действия добавляем в уже созданное меню «Плейлист»: лямбды захватывают
    // recommendationsAction, поэтому раньше него их создать нельзя.
    const auto showPlaylists = [contentStack, playlistsPanel, recommendationsAction] {
        recommendationsAction->setChecked(false);
        contentStack->setCurrentWidget(playlistsPanel);
    };
    playlistMenu->addSeparator();
    auto* myPlaylistsAction = playlistMenu->addAction(tr("Мои плейлисты"));
    connect(myPlaylistsAction, &QAction::triggered, this, showPlaylists);
    auto* newPlaylistAction = playlistMenu->addAction(tr("Создать плейлист…"));
    connect(newPlaylistAction, &QAction::triggered, this, [showPlaylists, playlistsPanel] {
        showPlaylists();
        playlistsPanel->createPlaylist();
    });

    serviceMenu->addSeparator();
    auto* nextEffectAction = serviceMenu->addAction(tr("Следующий эффект визуализации"));
    connect(nextEffectAction, &QAction::triggered, visualizer_, &Visualizer::cycleMode);

    auto* equalizerAction = serviceMenu->addAction(tr("Эквалайзер…"));
    equalizerAction->setIcon(style()->standardIcon(QStyle::SP_MediaVolume));
    connect(equalizerAction, &QAction::triggered, this, [this] {
        QMessageBox::information(this, tr("Эквалайзер"),
                                 tr("Эквалайзер пока не реализован."));
    });

    auto* personalizationMenu = menuBar()->addMenu(tr("Персонализация"));
    auto* volumeStyleGroup = new QActionGroup(this);
    volumeStyleGroup->setExclusive(true);

    auto* dialAction = personalizationMenu->addAction(tr("Круглая ручка громкости"));
    dialAction->setCheckable(true);
    auto* sliderAction = personalizationMenu->addAction(tr("Обычный ползунок громкости"));
    sliderAction->setCheckable(true);
    volumeStyleGroup->addAction(dialAction);
    volumeStyleGroup->addAction(sliderAction);

    QSettings settings;
    const bool useDial =
        settings.value(QStringLiteral("personalization/volumeDial"), false).toBool();
    (useDial ? dialAction : sliderAction)->setChecked(true);
    control_->setVolumeControlStyle(useDial);

    connect(volumeStyleGroup, &QActionGroup::triggered, this,
            [this, dialAction](QAction* action) {
                const bool dial = (action == dialAction);
                control_->setVolumeControlStyle(dial);
                QSettings().setValue(QStringLiteral("personalization/volumeDial"), dial);
            });

    personalizationMenu->addSeparator();
    auto* coverStyleGroup = new QActionGroup(this);
    coverStyleGroup->setExclusive(true);

    auto* staticCoverAction = personalizationMenu->addAction(tr("Обычная обложка"));
    staticCoverAction->setCheckable(true);
    auto* vinylCoverAction = personalizationMenu->addAction(tr("Крутящийся винил (обложка)"));
    vinylCoverAction->setCheckable(true);
    coverStyleGroup->addAction(staticCoverAction);
    coverStyleGroup->addAction(vinylCoverAction);

    const bool useVinylCover =
        settings.value(QStringLiteral("personalization/vinylCover"), false).toBool();
    (useVinylCover ? vinylCoverAction : staticCoverAction)->setChecked(true);
    connect(coverStyleGroup, &QActionGroup::triggered, this,
            [this, vinylCoverAction](QAction* action) {
                const bool vinyl = (action == vinylCoverAction);
                if (trackInfo_ != nullptr) trackInfo_->setVinylCover(vinyl);
                QSettings().setValue(QStringLiteral("personalization/vinylCover"), vinyl);
            });

    personalizationMenu->addSeparator();
    auto* languageMenu = personalizationMenu->addMenu(tr("Язык"));
    auto* languageGroup = new QActionGroup(this);
    languageGroup->setExclusive(true);

    auto* ruAction = languageMenu->addAction(QStringLiteral("Русский"));
    ruAction->setObjectName(QStringLiteral("languageRuAction"));
    ruAction->setCheckable(true);
    auto* enAction = languageMenu->addAction(QStringLiteral("English"));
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

    auto* helpMenu = menuBar()->addMenu(tr("Справка"));
    auto* aboutAction = helpMenu->addAction(tr("О программе"));
    connect(aboutAction, &QAction::triggered, this, [this] {
        QMessageBox::about(this, tr("О программе"),
                           tr("<b>LOCAL AUDIO PLAYER</b><br>"
                              "Локальный аудиоплеер с библиотекой, плейлистами "
                              "и визуализацией."));
    });

    // Правая колонка фиксированной ширины: текст переносится внутри поля,
    // а не расширяет его.
    auto* infoBox = new QWidget(central);
    infoBox->setFixedWidth(260);
    auto* infoColumn = new QVBoxLayout(infoBox);
    infoColumn->setContentsMargins(0, 0, 0, 0);
    infoColumn->setSpacing(8);
    trackInfo_ = new TrackInfoPanel(playlist_, infoBox);
    infoColumn->addWidget(trackInfo_, 0);

    // Под треком — вкладки «Текст песни» / «Очередь». Свернуть/развернуть
    // блок можно через контекстное меню по правой кнопке.
    auto* detailsPlaceholder =
        new QLabel(QStringLiteral("▸  ") + tr("Текст песни / Очередь"), infoBox);
    detailsPlaceholder->setStyleSheet(QStringLiteral("color: gray;"));
    detailsPlaceholder->setToolTip(tr("ПКМ — развернуть"));
    detailsPlaceholder->setContextMenuPolicy(Qt::CustomContextMenu);

    auto* detailTabs = new QTabWidget(infoBox);
    detailTabs->setDocumentMode(true);
    auto* lyricsPanel = new LyricsPanel(detailTabs);
    auto* queuePanel = new QueuePanel(playlist_, detailTabs);
    detailTabs->addTab(lyricsPanel, tr("Текст песни"));
    detailTabs->addTab(queuePanel, tr("Очередь"));

    auto* detailTabBar = detailTabs->tabBar();
    detailTabBar->setToolTip(tr("ПКМ — свернуть"));
    detailTabBar->setContextMenuPolicy(Qt::CustomContextMenu);
    detailTabs->setContextMenuPolicy(Qt::CustomContextMenu);

    infoColumn->addWidget(detailsPlaceholder, 0);
    infoColumn->addWidget(detailTabs, 1);
    // Когда вкладки свёрнуты, свободное место забирает этот распорка,
    // а заголовок остаётся сразу под информацией о треке.
    infoColumn->addSpacerItem(
        new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

    // По умолчанию блок всегда развёрнут при запуске.
    detailsPlaceholder->setVisible(false);
    detailTabs->setVisible(true);

    const auto applyDetailsExpanded = [detailsPlaceholder, detailTabs](bool expanded) {
        detailTabs->setVisible(expanded);
        detailsPlaceholder->setVisible(!expanded);
    };

    auto* detailsMenu = new QMenu(this);
    QAction* detailsToggleAction = detailsMenu->addAction(tr("Свернуть"));

    const auto showDetailsMenu = [detailsMenu, detailsToggleAction, detailTabs,
                                  applyDetailsExpanded](const QPoint& globalPos) {
        const bool expanded = detailTabs->isVisible();
        detailsToggleAction->setText(expanded ? tr("Свернуть") : tr("Развернуть"));
        if (detailsMenu->exec(globalPos) != detailsToggleAction) return;
        applyDetailsExpanded(!expanded);
    };

    connect(detailsPlaceholder, &QWidget::customContextMenuRequested, this,
            [showDetailsMenu, detailsPlaceholder](const QPoint& pos) {
                showDetailsMenu(detailsPlaceholder->mapToGlobal(pos));
            });
    connect(detailTabBar, &QWidget::customContextMenuRequested, this,
            [showDetailsMenu, detailTabBar](const QPoint& pos) {
                showDetailsMenu(detailTabBar->mapToGlobal(pos));
            });
    connect(detailTabs, &QWidget::customContextMenuRequested, this,
            [showDetailsMenu, detailTabs](const QPoint& pos) {
                showDetailsMenu(detailTabs->mapToGlobal(pos));
            });
    connect(lyricsPanel, &LyricsPanel::collapseRequested, this,
            [applyDetailsExpanded] { applyDetailsExpanded(false); });
    connect(queuePanel, &QueuePanel::collapseRequested, this,
            [applyDetailsExpanded] { applyDetailsExpanded(false); });

    // Обложка-винил крутится только во время воспроизведения.
    trackInfo_->setVinylCover(
        settings.value(QStringLiteral("personalization/vinylCover"), false).toBool());
    trackInfo_->setSpinning(engine_.isPlaying());
    connect(&engine_, &AudioEngine::stateChanged, trackInfo_, [this](bool playing) {
        trackInfo_->setSpinning(playing);
    });

    auto* topRow = new QHBoxLayout;
    topRow->setSpacing(10);
    topRow->addWidget(contentStack, 1);
    topRow->addWidget(infoBox, 0);

    layout->addLayout(topRow, 1);
    layout->addWidget(control_);
    setCentralWidget(central);

    // Единая точка открытия трека: смена текущего индекса и ручной выбор
    // из очереди. visualSource_ меняется только после успешного open().
    const auto openTrack = [this](int index) {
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
        // Источник уже очищен в AudioEngine::open — гасим и текущий индекс.
        playlist_.setCurrentIndex(-1);
    };
    connect(&playlist_, &Playlist::currentChanged, this, openTrack);

    connect(queuePanel, &QueuePanel::playRequested, this, [this](int index) {
        if (index < 0 || index >= playlist_.size()) return;
        playlist_.setCurrentIndex(index);
        engine_.play();
    });

    // Очередь — тот же Playlist, что видят ControlPanel и TrackInfoPanel,
    // поэтому ссылку не подменяем, а заменяем её содержимое целиком.
    const auto playPlaylist = [this](const QString& name, int startIndex) {
        const PlaylistStore::Entry* entry = store_.find(name);
        if (entry == nullptr || startIndex < 0 ||
            startIndex >= entry->playlist->size()) {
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
    };
    connect(playlistsPanel, &PlaylistsPanel::playRequested, this,
            [playPlaylist](const QString& name) { playPlaylist(name, 0); });
    connect(recommendationsPanel, &RecommendationsPanel::playRequested, this,
            [playPlaylist](const QString& name) { playPlaylist(name, 0); });
    connect(recommendationsPanel, &RecommendationsPanel::trackPlayRequested, this,
            playPlaylist);

    connect(libraryPanel, &LibraryPanel::trackPlaylistRequested, this, [this](int sourceRow) {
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
    });

    // Общее добавление без автозапуска: каталог и треки выбранного плейлиста.
    const auto appendToQueue = [this](const Track& track) {
        playlist_.add(track);
        // Индекс нужен, чтобы очередь показывала текущий трек; играть не начинаем.
        if (playlist_.currentIndex() < 0) playlist_.setCurrentIndex(0);
    };

    connect(libraryPanel, &LibraryPanel::trackQueued, this,
            [this, appendToQueue](int sourceRow) {
                const auto& tracks = library_.tracks();
                if (sourceRow < 0 || sourceRow >= static_cast<int>(tracks.size())) return;
                appendToQueue(tracks[static_cast<std::size_t>(sourceRow)]);
            });

    const auto queuePlaylistTrack = [this, appendToQueue](const QString& name, int trackIndex) {
        const PlaylistStore::Entry* entry = store_.find(name);
        if (entry == nullptr || trackIndex < 0 || trackIndex >= entry->playlist->size()) {
            return;
        }
        appendToQueue(entry->playlist->at(trackIndex));
    };
    connect(playlistsPanel, &PlaylistsPanel::trackQueueRequested, this, queuePlaylistTrack);
    connect(recommendationsPanel, &RecommendationsPanel::trackQueueRequested, this,
            queuePlaylistTrack);

    connect(control_, &ControlPanel::nextEffectRequested, visualizer_,
            &Visualizer::cycleMode);
    connect(visualizer_, &Visualizer::modeChanged, control_, [this] {
        control_->setEffectName(visualizer_->modeName());
    });
    control_->setEffectName(visualizer_->modeName());

    connect(libraryPanel, &LibraryPanel::trackActivated, this,
            [this, libraryPanel](int index) {
                const std::vector<Track> tracks = libraryPanel->tracksFrom(index);
                if (tracks.empty()) return;
                engine_.stop();
                // replaceTracks ставит индекс 0 и при shuffle перемешивает
                // только треки после выбранного.
                playlist_.replaceTracks(tracks);
                engine_.play();
            });

    openTrack(playlist_.currentIndex());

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
        connect(lyrics_, &LyricsService::lyricsLoading, lyricsPanel,
                [lyricsPanel](const std::filesystem::path&) { lyricsPanel->showLoading(); });
        connect(lyrics_, &LyricsService::lyricsReady, lyricsPanel,
                [lyricsPanel](const std::filesystem::path&, const LyricsResult& result) {
                    lyricsPanel->showLyrics(result);
                });
        connect(&playlist_, &Playlist::currentChanged, this, [this, lyricsPanel](int index) {
            if (index >= 0 && index < playlist_.size()) {
                lyrics_->request(playlist_.at(index));
            } else {
                lyrics_->cancel();
                lyricsPanel->clear();
            }
        });
        if (const Track* current = playlist_.current()) lyrics_->request(*current);
    }

    setWindowTitle(QStringLiteral("LOCAL AUDIO PLAYER"));
    resize(760, 560);

    retranslateUi_ = [this, musicMenu, openFileAction, prevAction, playAction, stopAction,
                      nextAction, muteAction, favoriteAction, quitAction, playlistMenu,
                      openFolderAction, clearPlaylistAction, myPlaylistsAction,
                      newPlaylistAction, serviceMenu, recommendationsAction, nextEffectAction,
                      equalizerAction, personalizationMenu, dialAction, sliderAction,
                      staticCoverAction, vinylCoverAction, languageMenu, helpMenu, aboutAction,
                      detailsPlaceholder, detailTabs, detailTabBar, detailsToggleAction] {
        musicMenu->setTitle(tr("Музыка"));
        openFileAction->setText(tr("Открыть файл…"));
        prevAction->setText(tr("Предыдущий трек"));
        playAction->setText(engine_.isPlaying() ? tr("Пауза") : tr("Играть"));
        stopAction->setText(tr("Стоп"));
        nextAction->setText(tr("Следующий трек"));
        muteAction->setText(tr("Приглушить звук"));
        favoriteAction->setText(tr("В любимые"));
        quitAction->setText(tr("Выход"));

        playlistMenu->setTitle(tr("Плейлист"));
        openFolderAction->setText(tr("Открыть папку…"));
        clearPlaylistAction->setText(tr("Очистить очередь"));
        myPlaylistsAction->setText(tr("Мои плейлисты"));
        newPlaylistAction->setText(tr("Создать плейлист…"));

        serviceMenu->setTitle(tr("Сервис"));
        recommendationsAction->setText(tr("Рекомендации"));
        nextEffectAction->setText(tr("Следующий эффект визуализации"));
        equalizerAction->setText(tr("Эквалайзер…"));

        personalizationMenu->setTitle(tr("Персонализация"));
        dialAction->setText(tr("Круглая ручка громкости"));
        sliderAction->setText(tr("Обычный ползунок громкости"));
        staticCoverAction->setText(tr("Обычная обложка"));
        vinylCoverAction->setText(tr("Крутящийся винил (обложка)"));
        languageMenu->setTitle(tr("Язык"));

        helpMenu->setTitle(tr("Справка"));
        aboutAction->setText(tr("О программе"));

        detailsPlaceholder->setText(QStringLiteral("▸  ") + tr("Текст песни / Очередь"));
        detailsPlaceholder->setToolTip(tr("ПКМ — развернуть"));
        detailTabs->setTabText(0, tr("Текст песни"));
        detailTabs->setTabText(1, tr("Очередь"));
        detailTabBar->setToolTip(tr("ПКМ — свернуть"));
        detailsToggleAction->setText(detailTabs->isVisible() ? tr("Свернуть")
                                                             : tr("Развернуть"));
        control_->setEffectName(visualizer_->modeName());
        if (hasDiscoveryResult_ && recommendationsPanel_ != nullptr) {
            recommendationsPanel_->setApiText(
                formatApiRecommendations(lastDiscoveryResult_));
        }
    };
    retranslateUi_();
}

void MainWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange && retranslateUi_) {
        retranslateUi_();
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
    recommendationsPanel_->setApiText(formatApiRecommendations(result));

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

QString MainWindow::formatApiRecommendations(
    const ArtistDiscoveryResult& result) const {
    auto translateError = [](const QString& error) {
        QString translated =
            QCoreApplication::translate("App", error.toUtf8().constData());
        return translated.isEmpty() ? error : translated;
    };

    if (!result.seedError.isEmpty()) {
        return tr("Ошибка MusicBrainz для «%1»: %2")
            .arg(result.queryArtist, translateError(result.seedError));
    }
    if (!result.seedFound) {
        if (result.loading) {
            return tr("Загрузка данных MusicBrainz для «%1»…")
                .arg(result.queryArtist);
        }
        return tr("Исполнитель «%1» не найден в MusicBrainz.")
            .arg(result.queryArtist);
    }

    QSet<QString> ownedArtists;
    QSet<QString> ownedAlbums;
    for (const Track& track : library_.tracks()) {
        const QString artistKey = track.artist.trimmed().toLower();
        if (!artistKey.isEmpty()) ownedArtists.insert(artistKey);
        if (track.artist.trimmed().compare(result.seedArtist.name,
                                           Qt::CaseInsensitive) == 0 &&
            !track.album.trimmed().isEmpty()) {
            ownedAlbums.insert(track.album.trimmed().toLower());
        }
    }

    QStringList lines;
    QString heading = result.seedArtist.name;
    if (!result.seedArtist.country.isEmpty()) {
        heading += QStringLiteral(" (%1)").arg(result.seedArtist.country);
    }
    lines << tr("Исполнитель (MusicBrainz): %1").arg(heading);
    if (!result.genres.isEmpty()) {
        lines << tr("Жанры: %1")
                     .arg(result.genres.mid(0, 6).join(QStringLiteral(", ")));
    }
    lines << QString();

    QList<MbReleaseGroup> candidates;
    for (const MbReleaseGroup& group : result.releaseGroups) {
        if (group.primaryType == QStringLiteral("Album") ||
            group.primaryType == QStringLiteral("EP")) {
            candidates.append(group);
        }
    }
    if (candidates.isEmpty()) candidates = result.releaseGroups;

    QList<MbReleaseGroup> missing;
    for (const MbReleaseGroup& group : candidates) {
        if (!ownedAlbums.contains(group.title.trimmed().toLower())) {
            missing.append(group);
        }
    }
    std::sort(missing.begin(), missing.end(),
              [](const MbReleaseGroup& a, const MbReleaseGroup& b) {
                  return a.firstReleaseDate > b.firstReleaseDate;
              });

    if (!result.releasesError.isEmpty()) {
        lines << tr("Не удалось получить список релизов: %1")
                     .arg(translateError(result.releasesError));
    } else if (result.loading && result.releaseGroups.isEmpty()) {
        lines << tr("Загрузка релизов…");
    } else if (missing.isEmpty()) {
        lines << tr("Все найденные релизы уже есть в вашей библиотеке.");
    } else {
        lines << tr("Релизы, которых нет в библиотеке:");
        const int count = std::min(10, static_cast<int>(missing.size()));
        for (int i = 0; i < count; ++i) {
            const MbReleaseGroup& g = missing.at(i);
            const QString date = g.firstReleaseDate.isEmpty()
                ? tr("дата неизвестна")
                : g.firstReleaseDate;
            const QString type = g.primaryType.isEmpty()
                ? QString()
                : QStringLiteral(" [%1]").arg(g.primaryType);
            lines << QStringLiteral("• %1 (%2)%3").arg(g.title, date, type);
        }
    }

    if (result.listenBrainzEnabled) {
        lines << QString();
        lines << tr("Похожие исполнители (ListenBrainz):");
        if (result.similarLoading && result.similarArtists.isEmpty()) {
            lines << tr("Загрузка похожих исполнителей из ListenBrainz…");
        } else if (!result.similarError.isEmpty()) {
            lines << tr("Не удалось получить похожих исполнителей: %1")
                         .arg(translateError(result.similarError));
        } else if (result.similarArtists.isEmpty()) {
            lines << tr("Похожие исполнители не найдены.");
        } else {
            for (const SimilarArtistDetails& sim : result.similarArtists) {
                QString artistLine = QStringLiteral("• %1").arg(sim.name);
                if (ownedArtists.contains(sim.name.trimmed().toLower())) {
                    artistLine += tr(" [в библиотеке]");
                }
                lines << artistLine;

                if (!sim.detailsLoaded) {
                    lines << tr("  Загрузка альбомов и треков…");
                } else {
                    if (!sim.albums.isEmpty()) {
                        QStringList albumLabels;
                        for (const LbReleaseGroup& album : sim.albums) {
                            QString label = album.title;
                            if (album.date.size() >= 4) {
                                label += QStringLiteral(" (%1)").arg(
                                    album.date.left(4));
                            }
                            albumLabels << label;
                        }
                        lines << tr("  Альбомы: %1")
                                     .arg(albumLabels.join(QStringLiteral(", ")));
                    }
                    if (!sim.tracks.isEmpty()) {
                        QStringList trackLabels;
                        for (const LbTopRecording& track : sim.tracks) {
                            trackLabels << track.title;
                        }
                        lines << tr("  Треки: %1")
                                     .arg(trackLabels.join(QStringLiteral(", ")));
                    }
                }
            }
        }
    }

    lines << QString();
    lines << tr("Сайд-проекты (MusicBrainz):");
    for (const ArtistSideProject& side : result.sideProjects) {
        QString attribution;
        if (!side.viaMember.isEmpty()) {
            attribution = tr(" — сайд-проект (%1)").arg(side.viaMember);
        } else if (side.relation == QStringLiteral("subgroup")) {
            attribution = tr(" — подгруппа");
        } else if (side.relation == QStringLiteral("collaboration")) {
            attribution = tr(" — коллаборация");
        } else if (side.relation == QStringLiteral("member")) {
            attribution = tr(" — участник");
        }
        QString sideLine = QStringLiteral("• %1%2").arg(side.name, attribution);
        if (ownedArtists.contains(side.name.trimmed().toLower())) {
            sideLine += tr(" [в библиотеке]");
        }
        lines << sideLine;
    }
    if (result.sideProjectsLoading) {
        lines << tr("Поиск сайд-проектов в MusicBrainz…");
    } else if (result.sideProjects.isEmpty()) {
        lines << tr("Сайд-проекты не найдены.");
    }

    return lines.join(QLatin1Char('\n'));
}
