#include "api/ApiCache.hpp"
#include "api/HttpClient.hpp"
#include "api/ListenBrainzClient.hpp"
#include "api/MusicBrainzClient.hpp"
#include "audio/AudioEngine.hpp"
#include "db/Database.hpp"
#include "gui/AdaptiveBackdrop.hpp"
#include "gui/AlbumCoverWidget.hpp"
#include "gui/AppTranslator.hpp"
#include "gui/ControlPanel.hpp"
#include "gui/FullscreenWindow.hpp"
#include "gui/GradientDialog.hpp"
#include "gui/LibraryPanel.hpp"
#include "gui/LyricsPanel.hpp"
#include "gui/MainWindow.hpp"
#include "gui/MiniPlayerWindow.hpp"
#include "gui/PlaylistsPanel.hpp"
#include "gui/QueuePanel.hpp"
#include "gui/RecommendationsPanel.hpp"
#include "gui/StatisticsDialog.hpp"
#include "gui/ThemeManager.hpp"
#include "gui/TransportIcons.hpp"
#include "gui/Visualizer.hpp"
#include "gui/VolumeDial.hpp"
#include "library/MusicLibrary.hpp"
#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"
#include "lyrics/LyricsService.hpp"
#include "recommend/RecommendationService.hpp"
#include "stats/ListeningStats.hpp"
#include "stats/StatsDatabase.hpp"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHeaderView>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTableView>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QtTest>

#include <attachedpictureframe.h>
#include <id3v2tag.h>
#include <tag.h>
#include <wavfile.h>

#include <cstdio>
#include <system_error>

namespace {

Track makeTrack(const QString& title) {
    Track track;
    track.title = title;
    track.artist = QStringLiteral("Artist");
    track.path = std::filesystem::path("music") / title.toStdString();
    return track;
}

QListWidget* childList(QWidget& panel, const char* name) {
    return panel.findChild<QListWidget*>(QLatin1String(name));
}

QToolButton* childButton(QWidget& panel, const char* name) {
    return panel.findChild<QToolButton*>(QLatin1String(name));
}

QString writeAudioFile(const QTemporaryDir& dir, const QString& name) {
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return QString();
    file.write(QByteArrayLiteral("test audio bytes"));
    return path;
}

Track makeTrackFromFile(const QString& file) {
    Track track;
    track.path = std::filesystem::u8path(file.toStdString());
    track.title = QFileInfo(file).completeBaseName();
    return track;
}

// Двойной клик по строке каталога. На offscreen-платформе Qt может не
// доставить синтетический doubleClick самому view — тогда сигнал активации
// эмитим напрямую, проверяемый обработчик MainWindow остаётся тем же.
bool activateCatalogRow(QTableView* view, const QString& title) {
    for (int row = 0; row < view->model()->rowCount(); ++row) {
        const QModelIndex index = view->model()->index(row, 1);
        if (index.data(Qt::DisplayRole).toString() != title) continue;
        const QRect rect = view->visualRect(index);
        if (!rect.isValid()) return false;

        QSignalSpy activated(view, &QAbstractItemView::activated);
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, Qt::NoModifier,
                           rect.center());
        if (activated.count() == 0) {
            QMetaObject::invokeMethod(view, "activated", Qt::DirectConnection,
                                      Q_ARG(QModelIndex, index));
        }
        return true;
    }
    return false;
}

// Открывает контекстное меню тем же событием, что присылает оконная система,
// и выбирает пункт по точному тексту. Пункт активируется клавиатурой самого
// QMenu: синтетический клик по виджету меню ломает состояние popup у Qt.
bool chooseMenuItem(QWidget* viewport, const QPoint& pos, const QString& text) {
    bool clicked = false;
    QTimer::singleShot(50, viewport, [&clicked, text] {
        QMenu* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if (menu == nullptr) {
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                auto* candidate = qobject_cast<QMenu*>(widget);
                if (candidate != nullptr && candidate->isVisible()) {
                    menu = candidate;
                    break;
                }
            }
        }
        if (menu == nullptr) return;

        QAction* action = nullptr;
        for (QAction* candidate : menu->actions()) {
            if (candidate->text() == text) {
                action = candidate;
                break;
            }
        }
        if (action == nullptr) {
            menu->close();
            return;
        }
        menu->setActiveAction(action);
        QTest::keyClick(menu, Qt::Key_Return);
        clicked = true;
    });
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, viewport->mapToGlobal(pos));
    QApplication::sendEvent(viewport, &event);
    return clicked;
}

class FakeApiHttpClient : public IHttpClient {
public:
    void get(const QUrl& url, const QHash<QString, QString>&,
             std::function<void(const HttpResult&)> done) override {
        HttpResult result;
        result.status = 200;
        const QString path = url.path();
        if (path.contains(QStringLiteral("/release-group"))) {
            result.body = QByteArrayLiteral(
                R"({"release-groups":[)"
                R"({"id":"rg1","title":"Dummy","primary-type":"Album","first-release-date":"1994-08-22"},)"
                R"({"id":"rg2","title":"Third","primary-type":"Album","first-release-date":"2008-04-28"}]})");
        } else if (path.contains(QStringLiteral("/artist/")) &&
                   !path.endsWith(QStringLiteral("/artist/"))) {
            result.body = QByteArrayLiteral(
                R"({"id":"mbid-1","name":"Portishead","genres":[{"name":"trip hop","count":10}]})");
        } else {
            result.body = QByteArrayLiteral(
                R"({"artists":[{"id":"mbid-1","name":"Portishead","score":100,"type":"Group","country":"GB"}]})");
        }
        QTimer::singleShot(0, [done = std::move(done), result]() { done(result); });
    }
    void cancel() override {}
};

bool writeTaggedWav(const QString& filePath, const char* title,
                    const char* artist, const char* album,
                    unsigned int trackNumber = 0) {
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const quint32 dataSize = 1600;
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + dataSize);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1)
        << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << dataSize;
    file.write(QByteArray(static_cast<int>(dataSize), '\0'));
    file.close();

#ifdef _WIN32
    TagLib::RIFF::WAV::File wav(filePath.toStdWString().c_str());
#else
    TagLib::RIFF::WAV::File wav(filePath.toUtf8().constData());
#endif
    if (!wav.isValid() || wav.tag() == nullptr) return false;
    wav.tag()->setTitle(title);
    wav.tag()->setArtist(artist);
    wav.tag()->setAlbum(album);
    if (trackNumber > 0) wav.tag()->setTrack(trackNumber);
    return wav.save();
}

}  // namespace

class GuiTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void queueShowsAndEditsPlaylist();
    void autoAdvanceStopsAtEnd();
    void singleTrackDoesNotWrap();
    void transportButtonsAndClickableSeek();
    void playlistsPanelPlaysSelected();
    void recommendationCardsShowRealCounts();
    void recommendationTrackActivationPlaysFromSelected();
    void libraryContextMenuActions();
    void catalogSwitchesBetweenTracksAndAlbumsView();
    void albumActivationReplacesQueueWithAlbumTracks();
    void playlistPanelAddsFilesAndQueuesTrack();
    void playlistPanelDeletesTracksAndPlaylists();
    void playlistPanelShowsAndHydratesAlbumCovers();
    void mainWindowDoesNotRestoreLibraryAsQueue();
    void playingPlaylistReplacesPreviousQueue();
    void activatingCatalogTrackBuildsAndShufflesQueue();
    void shufflePrevReturnsPreviouslyPlayedTracks();
    void shuffleNextFollowsVisibleQueueOrder();
    void shuffleAutoAdvanceStopsAtEnd();
    void libraryStatisticsDialogShowsPeriodStats();
    void lyricsServiceUpdatesLyricsPanel();
    void syncedLyricsHighlightsAndSeeksOnClick();
    void syncedLyricsOffsetShiftsHighlightAndSeeks();
    void musicBrainzUpdatesRecommendationsApiText();
    void musicBrainzAndListenBrainzShowSimilarAndSideProjects();
    void languageSwitchTranslatesUiAndPersists();
    void themeSwitchAppliesStylesheetAndPersists();
    void adaptiveThemePersistsAndRendersVibrantBackdrop();
    void customGradientThemeAndDialog();
    void miniModeTogglesAndRestoresMainWindow();
    void fullscreenModeAdaptiveBackdropLyricsAndToggle();
    void columnHeadersFitAndMuteControlsSync();
    void shortcutsWorkAndIgnoreSearchInput();
};

// Библиотека и MainWindow читают QSettings: в тестовом режиме они не должны
// касаться реальной папки пользователя.
void GuiTest::initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("AudioPlayerTests"));
    QCoreApplication::setApplicationName(QStringLiteral("GuiTests"));
    QSettings().clear();
    AppTranslator::apply(QStringLiteral("ru"));
}

void GuiTest::queueShowsAndEditsPlaylist() {
    Playlist playlist;
    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));
    playlist.add(makeTrack(QStringLiteral("c")));
    playlist.setCurrentIndex(1);

    QueuePanel panel(playlist);
    QListWidget* list = childList(panel, "queueList");
    QVERIFY(list != nullptr);
    QCOMPARE(list->count(), 3);
    QVERIFY(list->item(1)->text().startsWith(QStringLiteral("▶ ")));
    QVERIFY(!list->item(0)->text().startsWith(QStringLiteral("▶ ")));
    QVERIFY(list->item(1)->text().contains(QStringLiteral("b")));

    // b ниже: порядок a, c, b; текущим остаётся сам b.
    list->setCurrentRow(1);
    QToolButton* down = childButton(panel, "queueDownButton");
    QVERIFY(down != nullptr);
    QVERIFY(down->isEnabled());
    down->click();

    QCOMPARE(playlist.at(0).title, QStringLiteral("a"));
    QCOMPARE(playlist.at(1).title, QStringLiteral("c"));
    QCOMPARE(playlist.at(2).title, QStringLiteral("b"));
    QCOMPARE(playlist.currentIndex(), 2);
    QVERIFY(playlist.current() != nullptr);
    QCOMPARE(playlist.current()->title, QStringLiteral("b"));
    QCOMPARE(list->currentRow(), 2);

    // Удаление текущего b оставляет текущим следующий за ним c.
    QToolButton* remove = childButton(panel, "queueRemoveButton");
    QVERIFY(remove != nullptr);
    QVERIFY(remove->isEnabled());
    remove->click();

    QCOMPARE(playlist.size(), 2);
    QCOMPARE(playlist.at(0).title, QStringLiteral("a"));
    QCOMPARE(playlist.at(1).title, QStringLiteral("c"));
    QCOMPARE(playlist.currentIndex(), 1);
    QCOMPARE(playlist.current()->title, QStringLiteral("c"));
    QCOMPARE(list->currentRow(), 1);

    playlist.clear();
    QLabel* empty = panel.findChild<QLabel*>(QStringLiteral("queueEmptyLabel"));
    QVERIFY(empty != nullptr);
    QVERIFY(!empty->isHidden());
    QVERIFY(list->isHidden());
    QVERIFY(!childButton(panel, "queueUpButton")->isEnabled());
    QVERIFY(!down->isEnabled());
    QVERIFY(!remove->isEnabled());
}

void GuiTest::autoAdvanceStopsAtEnd() {
    AudioEngine engine;
    Playlist playlist;
    ControlPanel panel(engine, playlist);
    playlist.add(makeTrack(QStringLiteral("a")));
    playlist.add(makeTrack(QStringLiteral("b")));
    playlist.setCurrentIndex(0);

    QVERIFY(QMetaObject::invokeMethod(&engine, "mediaFinished", Qt::DirectConnection));
    QCOMPARE(playlist.currentIndex(), 1);

    // Конец списка при Repeat::Off останавливает очередь.
    QVERIFY(QMetaObject::invokeMethod(&engine, "mediaFinished", Qt::DirectConnection));
    QCOMPARE(playlist.currentIndex(), 1);
    QVERIFY(!engine.isPlaying());

    playlist.setRepeat(Playlist::Repeat::Playlist);
    QVERIFY(QMetaObject::invokeMethod(&engine, "mediaFinished", Qt::DirectConnection));
    QCOMPARE(playlist.currentIndex(), 0);
}

void GuiTest::singleTrackDoesNotWrap() {
    AudioEngine engine;
    Playlist playlist;
    ControlPanel panel(engine, playlist);
    playlist.add(makeTrack(QStringLiteral("only")));
    playlist.setCurrentIndex(0);

    QVERIFY(QMetaObject::invokeMethod(&engine, "mediaFinished", Qt::DirectConnection));

    QCOMPARE(playlist.currentIndex(), 0);
    QVERIFY(!engine.isPlaying());
}

void GuiTest::transportButtonsAndClickableSeek() {
    AudioEngine engine;
    Playlist playlist;
    ControlPanel panel(engine, playlist);
    panel.resize(900, 200);
    panel.show();
    QTest::qWait(20);

    QToolButton* prev = childButton(panel, "prevButton");
    QToolButton* play = childButton(panel, "playButton");
    QToolButton* stop = childButton(panel, "stopButton");
    QToolButton* next = childButton(panel, "nextButton");
    QToolButton* repeat = childButton(panel, "repeatButton");
    QToolButton* shuffle = childButton(panel, "shuffleButton");
    QToolButton* effect = childButton(panel, "effectButton");
    QVERIFY(prev != nullptr);
    QVERIFY(play != nullptr);
    QVERIFY(stop != nullptr);
    QVERIFY(next != nullptr);
    QVERIFY(repeat != nullptr);
    QVERIFY(shuffle != nullptr);
    QVERIFY(effect != nullptr);

    // Кнопки теперь рисуются иконками, а не Unicode-символами.
    for (QToolButton* button : {prev, play, stop, next, repeat, shuffle, effect}) {
        QVERIFY(!button->icon().isNull());
        QVERIFY(button->text().isEmpty());
    }
    // Центральная play/pause заметно крупнее соседних кнопок.
    QVERIFY(play->width() >= 48);
    QVERIFY(play->height() >= 48);
    QVERIFY(play->width() > prev->width());
    // Repeat и Shuffle под Next/Previous, а ручка громкости крупнее прежнего.
    QVERIFY(shuffle->y() > prev->y());
    QVERIFY(repeat->y() > next->y());
    QVERIFY(qAbs(shuffle->y() - stop->y()) <= 4);
    QVERIFY(qAbs(repeat->y() - effect->y()) <= 4);
    auto* dial = panel.findChild<VolumeDial*>();
    QVERIFY(dial != nullptr);
    QVERIFY(dial->sizeHint().width() >= 112);
    QVERIFY(dial->sizeHint().height() >= 112);

    QSlider* seek = panel.findChild<QSlider*>(QStringLiteral("seekSlider"));
    QVERIFY(seek != nullptr);
    seek->setRange(0, 100000);
    seek->setValue(0);

    QSignalSpy seekSpy(&engine, &AudioEngine::seeked);
    const int seekY = seek->height() / 2;
    QTest::mouseClick(seek, Qt::LeftButton, Qt::NoModifier,
                      QPoint(seek->width() * 3 / 4, seekY));
    QVERIFY(seek->value() > 60000);
    QVERIFY(seek->value() < 95000);
    QCOMPARE(seekSpy.count(), 1);

    // Повторный клик переносит ползунок в новую точку, включая левую часть.
    QTest::mouseClick(seek, Qt::LeftButton, Qt::NoModifier,
                      QPoint(seek->width() / 4, seekY));
    QVERIFY(seek->value() > 5000);
    QVERIFY(seek->value() < 45000);
    QCOMPARE(seekSpy.count(), 2);

    QSlider* volume = panel.findChild<QSlider*>(QStringLiteral("volumeSlider"));
    QVERIFY(volume != nullptr);
    QLabel* volumeIcon = panel.findChild<QLabel*>(QStringLiteral("volumeIcon"));
    QVERIFY(volumeIcon != nullptr);
    QVERIFY(!volumeIcon->pixmap().isNull());
    QVERIFY(volumeIcon->isVisible());
    QTest::mouseClick(volume, Qt::LeftButton, Qt::NoModifier,
                      QPoint(volume->width() / 4, volume->height() / 2));
    QVERIFY(volume->value() > 5);
    QVERIFY(volume->value() < 50);
    QCOMPARE(qRound(engine.volume()), volume->value());
    // Иконка колонки скрывается вместе с ползунком при включении ручки.
    panel.setVolumeControlStyle(true);
    QApplication::processEvents();
    QVERIFY(!volumeIcon->isVisible());
    QVERIFY(dial->width() >= 112);
    QVERIFY(dial->height() >= 112);
    panel.setVolumeControlStyle(false);
    QVERIFY(volumeIcon->isVisible());

    // С активной QSS-темой геометрия дорожки считается через style sheet —
    // клик по-прежнему должен попадать в нужную позицию.
    ThemeManager::apply(QStringLiteral("dark"));
    QApplication::processEvents();
    seek->setValue(0);
    seekSpy.clear();
    QTest::mouseClick(seek, Qt::LeftButton, Qt::NoModifier,
                      QPoint(seek->width() * 3 / 4, seek->height() / 2));
    QVERIFY(seek->value() > 60000);
    QVERIFY(seek->value() < 95000);
    QCOMPARE(seekSpy.count(), 1);
    QVERIFY(!play->icon().isNull());
    ThemeManager::apply(QStringLiteral("system"));
    QApplication::processEvents();
}

void GuiTest::playlistsPanelPlaysSelected() {
    PlaylistStore store;
    QVERIFY(store.create(QStringLiteral("Вечер")));
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), makeTrack(QStringLiteral("song"))));

    PlaylistsPanel panel(store);
    QListWidget* playlists = childList(panel, "playlistsList");
    QListWidget* tracks = childList(panel, "playlistTracksList");
    auto* play = panel.findChild<QPushButton*>(QStringLiteral("playPlaylistButton"));
    QVERIFY(playlists != nullptr);
    QVERIFY(tracks != nullptr);
    QVERIFY(play != nullptr);
    QCOMPARE(playlists->count(), 1);

    playlists->setCurrentRow(0);
    QCOMPARE(tracks->count(), 1);
    QVERIFY(tracks->item(0)->text().contains(QStringLiteral("song")));
    QVERIFY(play->isEnabled());

    QSignalSpy requested(&panel, &PlaylistsPanel::playRequested);
    play->click();
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.at(0).at(0).toString(), QStringLiteral("Вечер"));
}

void GuiTest::recommendationCardsShowRealCounts() {
    PlaylistStore store;
    store.ensureRecommended();
    RecommendationsPanel panel(store);
    panel.resize(900, 600);
    panel.show();
    QTest::qWait(20);

    const auto cards =
        panel.findChildren<QToolButton*>(QStringLiteral("recommendationCard"));
    QCOMPARE(cards.size(), 4);
    for (QToolButton* card : cards) {
        QVERIFY(card->text().contains(QStringLiteral("Треков: 0")));
        QVERIFY(!card->text().contains(QStringLiteral("15 треков")));
        QVERIFY(!card->text().contains(QStringLiteral("8 треков")));
        QVERIFY(!card->text().contains(QStringLiteral("12 треков")));
        QVERIFY(!card->text().contains(QStringLiteral("24 трека")));
    }

    Track first = makeTrack(QStringLiteral("x"));
    QImage img(16, 16, QImage::Format_RGB32);
    img.fill(Qt::red);
    QBuffer buffer(&first.coverData);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(img.save(&buffer, "PNG"));

    QVERIFY(store.addTrack(QStringLiteral("Для вечера"), first));
    QVERIFY(store.addTrack(QStringLiteral("Для вечера"), makeTrack(QStringLiteral("y"))));

    const auto updated =
        panel.findChildren<QToolButton*>(QStringLiteral("recommendationCard"));
    QCOMPARE(updated.size(), 4);
    int withTwoTracks = 0;
    QToolButton* eveningCard = nullptr;
    QToolButton* emptyCard = nullptr;
    QString eveningName;
    QString emptyName;
    for (QToolButton* card : updated) {
        if (card->text().contains(QStringLiteral("Треков: 2"))) {
            ++withTwoTracks;
            QVERIFY(card->text().contains(QStringLiteral("Для вечера")));
            eveningCard = card;
            eveningName = card->property("folderName").toString();
        } else {
            QVERIFY(card->text().contains(QStringLiteral("Треков: 0")));
            if (emptyCard == nullptr) {
                emptyCard = card;
                emptyName = card->property("folderName").toString();
            }
        }
    }
    QCOMPARE(withTwoTracks, 1);
    QVERIFY(eveningCard != nullptr);
    QVERIFY(emptyCard != nullptr);

    auto* view = panel.findChild<QTableView*>(QStringLiteral("recommendationTracksView"));
    auto* folderTitle =
        panel.findChild<QLabel*>(QStringLiteral("recommendationFolderTitle"));
    auto* emptyLabel = panel.findChild<QLabel*>(QStringLiteral("recommendationEmptyLabel"));
    auto* playButton = panel.findChild<QPushButton*>(QStringLiteral("playRecommendationButton"));
    auto* backToFolders =
        panel.findChild<QPushButton*>(QStringLiteral("recommendationBackToFoldersButton"));
    QVERIFY(view != nullptr);
    QVERIFY(folderTitle != nullptr);
    QVERIFY(emptyLabel != nullptr);
    QVERIFY(playButton != nullptr);
    QVERIFY(backToFolders != nullptr);
    QVERIFY(!view->isVisible());

    // Клик по карточке открывает страницу папки как в каталоге, не заменяя очередь сразу.
    QSignalSpy playRequested(&panel, &RecommendationsPanel::playRequested);
    eveningCard->click();
    QCOMPARE(playRequested.count(), 0);
    QCOMPARE(folderTitle->text(), QStringLiteral("Для вечера"));
    QCOMPARE(view->model()->rowCount(), 2);
    QCOMPARE(view->model()->index(0, 1).data(Qt::DisplayRole).toString(), QStringLiteral("x"));
    QCOMPARE(view->model()->index(1, 1).data(Qt::DisplayRole).toString(), QStringLiteral("y"));
    QCOMPARE(view->model()->index(0, 2).data(Qt::DisplayRole).toString(), QStringLiteral("Artist"));
    QVERIFY(!view->model()->index(0, 1).data(Qt::DecorationRole).value<QIcon>().isNull());
    QVERIFY(!view->model()->index(1, 1).data(Qt::DecorationRole).value<QIcon>().isNull());
    QVERIFY(view->isVisible());
    QVERIFY(!emptyLabel->isVisible());
    QVERIFY(playButton->isEnabled());

    playButton->click();
    QCOMPARE(playRequested.count(), 1);
    QCOMPARE(playRequested.at(0).at(0).toString(), QStringLiteral("Для вечера"));

    QSignalSpy trackPlayRequested(&panel, &RecommendationsPanel::trackPlayRequested);
    QVERIFY(activateCatalogRow(view, QStringLiteral("y")));
    QCOMPARE(trackPlayRequested.count(), 1);
    QCOMPARE(trackPlayRequested.at(0).at(0).toString(), QStringLiteral("Для вечера"));
    QCOMPARE(trackPlayRequested.at(0).at(1).toInt(), 1);

    QSignalSpy trackQueueRequested(&panel, &RecommendationsPanel::trackQueueRequested);
    const QPoint firstPos = view->visualRect(view->model()->index(0, 1)).center();
    QVERIFY(chooseMenuItem(view->viewport(), firstPos, QStringLiteral("Добавить в очередь")));
    QCOMPARE(trackQueueRequested.count(), 1);
    QCOMPARE(trackQueueRequested.at(0).at(0).toString(), QStringLiteral("Для вечера"));
    QCOMPARE(trackQueueRequested.at(0).at(1).toInt(), 0);

    backToFolders->click();
    QVERIFY(!view->isVisible());

    // Отложенный LanguageChange перестраивает карточки, поэтому после
    // обработки событий (например, во время контекстного меню) ищем их заново.
    auto findCard = [&panel](const QString& folderName) -> QToolButton* {
        for (QToolButton* card :
             panel.findChildren<QToolButton*>(QStringLiteral("recommendationCard"))) {
            if (card->property("folderName").toString() == folderName) return card;
        }
        return nullptr;
    };
    QToolButton* refreshedEveningCard = findCard(eveningName);
    QVERIFY(refreshedEveningCard != nullptr);
    QVERIFY(refreshedEveningCard->isVisible());

    QToolButton* refreshedEmptyCard = findCard(emptyName);
    QVERIFY(refreshedEmptyCard != nullptr);
    refreshedEmptyCard->click();
    QCOMPARE(view->model()->rowCount(), 0);
    QVERIFY(!view->isVisible());
    QVERIFY(emptyLabel->isVisible());
    QVERIFY(!playButton->isEnabled());
}

void GuiTest::recommendationTrackActivationPlaysFromSelected() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString rec0 = writeAudioFile(dir, QStringLiteral("rec-0.mp3"));
    const QString rec1 = writeAudioFile(dir, QStringLiteral("rec-1.mp3"));
    const QString rec2 = writeAudioFile(dir, QStringLiteral("rec-2.mp3"));
    QVERIFY(!rec0.isEmpty());
    QVERIFY(!rec1.isEmpty());
    QVERIFY(!rec2.isEmpty());

    MusicLibrary library;
    Playlist queue;
    PlaylistStore store;
    store.ensureRecommended();
    QVERIFY(store.addTrack(QStringLiteral("Для вечера"), makeTrackFromFile(rec0)));
    QVERIFY(store.addTrack(QStringLiteral("Для вечера"), makeTrackFromFile(rec1)));
    QVERIFY(store.addTrack(QStringLiteral("Для вечера"), makeTrackFromFile(rec2)));

    AudioEngine engine;
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);
    window.resize(900, 600);
    window.show();
    QTest::qWait(20);

    RecommendationsPanel* panel = window.findChild<RecommendationsPanel*>();
    QVERIFY(panel != nullptr);

    QToolButton* eveningCard = nullptr;
    for (QToolButton* card :
         panel->findChildren<QToolButton*>(QStringLiteral("recommendationCard"))) {
        if (card->property("folderName").toString() == QStringLiteral("Для вечера")) {
            eveningCard = card;
            break;
        }
    }
    QVERIFY(eveningCard != nullptr);
    eveningCard->click();

    auto* view = panel->findChild<QTableView*>(QStringLiteral("recommendationTracksView"));
    QVERIFY(view != nullptr);
    QCOMPARE(view->model()->rowCount(), 3);

    QVERIFY(activateCatalogRow(view, QStringLiteral("rec-1")));

    QCOMPARE(queue.size(), 2);
    QCOMPARE(queue.currentIndex(), 0);
    QVERIFY(queue.at(0).path == std::filesystem::u8path(rec1.toStdString()));
    QVERIFY(queue.at(1).path == std::filesystem::u8path(rec2.toStdString()));
}

void GuiTest::libraryContextMenuActions() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(!writeAudioFile(dir, QStringLiteral("song.mp3")).isEmpty());

    MusicLibrary library;
    library.scan(std::filesystem::u8path(dir.path().toStdString()));
    QCOMPARE(static_cast<int>(library.tracks().size()), 1);

    LibraryPanel panel(library);
    panel.resize(900, 500);
    panel.show();
    QTest::qWait(20);

    QTableView* view = panel.findChild<QTableView*>();
    QVERIFY(view != nullptr);
    QCOMPARE(view->model()->rowCount(), 1);
    const QPoint pos = view->visualRect(view->model()->index(0, 1)).center();

    QSignalSpy queued(&panel, &LibraryPanel::trackQueued);
    QVERIFY(chooseMenuItem(view->viewport(), pos, QStringLiteral("Добавить в очередь")));
    QCOMPARE(queued.count(), 1);
    QCOMPARE(queued.at(0).at(0).toInt(), 0);

    QSignalSpy toPlaylist(&panel, &LibraryPanel::trackPlaylistRequested);
    QVERIFY(chooseMenuItem(view->viewport(), pos, QStringLiteral("Добавить в плейлист…")));
    QCOMPARE(toPlaylist.count(), 1);
    QCOMPARE(toPlaylist.at(0).at(0).toInt(), 0);
}

void GuiTest::catalogSwitchesBetweenTracksAndAlbumsView() {
    QSettings().remove(QStringLiteral("library/viewMode"));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString musicDir = dir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/nee_nah.wav"),
                           "nee-nah", "21 Savage, Travis Scott, Metro Boomin",
                           "american dream", 3));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/redrum.wav"),
                           "redrum", "21 Savage", "american dream", 1));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/bonnet.wav"),
                           "should've wore a bonnet", "21 Savage, Brent Faiyaz",
                           "american dream", 2));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/bastard.wav"),
                           "Bastard", "Tyler, The Creator", "Bastard", 1));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/solo_a.wav"),
                           "Solo A", "Artist One", "", 0));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/solo_b.wav"),
                           "Solo B", "Artist Two", "", 0));

    MusicLibrary library;
    library.scan(pathFromDb(musicDir));
    QCOMPARE(static_cast<int>(library.tracks().size()), 6);

    LibraryPanel panel(library);
    panel.resize(900, 600);
    panel.show();
    QTest::qWait(20);

    auto* modeCombo =
        panel.findChild<QComboBox*>(QStringLiteral("catalogViewModeCombo"));
    auto* stack =
        panel.findChild<QStackedWidget*>(QStringLiteral("libraryViewStack"));
    auto* tracksView = panel.findChild<QTableView*>();
    auto* albumsView =
        panel.findChild<QListWidget*>(QStringLiteral("libraryAlbumsView"));
    auto* albumPage = panel.findChild<QWidget*>(QStringLiteral("libraryAlbumPage"));
    auto* albumTitle =
        panel.findChild<QLabel*>(QStringLiteral("libraryAlbumTitle"));
    auto* albumMeta = panel.findChild<QLabel*>(QStringLiteral("libraryAlbumMeta"));
    auto* playAlbum =
        panel.findChild<QPushButton*>(QStringLiteral("playAlbumButton"));
    auto* backToAlbums =
        panel.findChild<QPushButton*>(QStringLiteral("albumBackToAlbumsButton"));
    auto* albumTracksView =
        panel.findChild<QTableView*>(QStringLiteral("libraryAlbumTracksView"));
    QVERIFY(modeCombo != nullptr);
    QVERIFY(stack != nullptr);
    QVERIFY(tracksView != nullptr);
    QVERIFY(albumsView != nullptr);
    QVERIFY(albumPage != nullptr);
    QVERIFY(albumTitle != nullptr);
    QVERIFY(albumMeta != nullptr);
    QVERIFY(playAlbum != nullptr);
    QVERIFY(backToAlbums != nullptr);
    QVERIFY(albumTracksView != nullptr);
    QCOMPARE(modeCombo->count(), 2);
    QCOMPARE(modeCombo->currentIndex(), 0);
    QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(tracksView));
    QCOMPARE(tracksView->model()->rowCount(), 6);

    // Альбомы с разными фитами и треки без альбома не дробятся на дубликаты.
    QCOMPARE(albumsView->count(), 3);
    QVERIFY(albumsView->iconSize().width() >= 128);
    QVERIFY(albumsView->item(2)->text().contains(QStringLiteral("Без альбома")));
    QListWidgetItem* dreamAlbum = nullptr;
    QListWidgetItem* bastardAlbum = nullptr;
    QListWidgetItem* unknownAlbum = nullptr;
    for (int i = 0; i < albumsView->count(); ++i) {
        QListWidgetItem* item = albumsView->item(i);
        if (item->text().contains(QStringLiteral("american dream"))) dreamAlbum = item;
        if (item->text().contains(QStringLiteral("Bastard"))) bastardAlbum = item;
        if (item->text().contains(QStringLiteral("Без альбома"))) unknownAlbum = item;
    }
    QVERIFY(dreamAlbum != nullptr);
    QVERIFY(bastardAlbum != nullptr);
    QVERIFY(unknownAlbum != nullptr);
    QVERIFY(dreamAlbum->text().contains(QStringLiteral("21 Savage")));
    QVERIFY(dreamAlbum->text().contains(QStringLiteral("Треков: 3")));
    QVERIFY(bastardAlbum->text().contains(QStringLiteral("Tyler, The Creator")));
    QVERIFY(bastardAlbum->text().contains(QStringLiteral("Треков: 1")));
    QVERIFY(unknownAlbum->text().contains(QStringLiteral("Разные исполнители")));
    QVERIFY(unknownAlbum->text().contains(QStringLiteral("Треков: 2")));
    QVERIFY(!dreamAlbum->icon().isNull());

    modeCombo->setCurrentIndex(1);
    QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(albumsView));
    QCOMPARE(QSettings().value(QStringLiteral("library/viewMode")).toString(),
             QStringLiteral("albums"));

    auto* search = panel.findChild<QLineEdit*>();
    QVERIFY(search != nullptr);
    search->setText(QStringLiteral("Travis Scott"));
    QVERIFY(!dreamAlbum->isHidden());
    QVERIFY(bastardAlbum->isHidden());
    QVERIFY(unknownAlbum->isHidden());
    search->clear();
    QVERIFY(!dreamAlbum->isHidden());
    QVERIFY(!bastardAlbum->isHidden());
    QVERIFY(!unknownAlbum->isHidden());

    // Клик по альбому открывает страницу со списком треков, не запуская воспроизведение.
    QSignalSpy activated(&panel, &LibraryPanel::albumActivated);
    emit albumsView->itemClicked(dreamAlbum);
    QCOMPARE(activated.count(), 0);
    QCOMPARE(stack->currentWidget(), albumPage);
    QCOMPARE(albumTitle->text(), QStringLiteral("american dream"));
    QCOMPARE(albumMeta->text(), QStringLiteral("21 Savage • Треков: 3"));
    QCOMPARE(albumTracksView->model()->rowCount(), 3);
    QCOMPARE(albumTracksView->model()->index(0, 1).data(Qt::DisplayRole).toString(),
             QStringLiteral("redrum"));
    QCOMPARE(albumTracksView->model()->index(1, 1).data(Qt::DisplayRole).toString(),
             QStringLiteral("should've wore a bonnet"));
    QCOMPARE(albumTracksView->model()->index(2, 1).data(Qt::DisplayRole).toString(),
             QStringLiteral("nee-nah"));

    playAlbum->click();
    QCOMPARE(activated.count(), 1);
    const QList<int> rows = activated.at(0).at(0).value<QList<int>>();
    QCOMPARE(rows.size(), 3);
    for (int row : rows) {
        QVERIFY(row >= 0 && row < static_cast<int>(library.tracks().size()));
        QCOMPARE(library.tracks()[static_cast<std::size_t>(row)].album,
                 QStringLiteral("american dream"));
    }

    const QPoint trackPos =
        albumTracksView->visualRect(albumTracksView->model()->index(1, 1)).center();
    QSignalSpy trackQueued(&panel, &LibraryPanel::trackQueued);
    QVERIFY(chooseMenuItem(albumTracksView->viewport(), trackPos,
                           QStringLiteral("Добавить в очередь")));
    QCOMPARE(trackQueued.count(), 1);
    QCOMPARE(trackQueued.at(0).at(0).toInt(), rows.at(1));

    QSignalSpy trackToPlaylist(&panel, &LibraryPanel::trackPlaylistRequested);
    QVERIFY(chooseMenuItem(albumTracksView->viewport(), trackPos,
                           QStringLiteral("Добавить в плейлист…")));
    QCOMPARE(trackToPlaylist.count(), 1);
    QCOMPARE(trackToPlaylist.at(0).at(0).toInt(), rows.at(1));

    backToAlbums->click();
    QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(albumsView));

    // Активация клавиатурой также открывает страницу альбома, а не запускает сразу.
    emit albumsView->itemActivated(bastardAlbum);
    QCOMPARE(activated.count(), 1);
    QCOMPARE(stack->currentWidget(), albumPage);
    QCOMPARE(albumTitle->text(), QStringLiteral("Bastard"));

    AppTranslator::apply(QStringLiteral("en"));
    QApplication::processEvents();
    QCOMPARE(backToAlbums->text(), QStringLiteral("Back to albums"));
    bool foundEnglishUnknown = false;
    for (int i = 0; i < albumsView->count(); ++i) {
        const QString text = albumsView->item(i)->text();
        if (text.contains(QStringLiteral("Unknown album")) &&
            text.contains(QStringLiteral("Various artists"))) {
            foundEnglishUnknown = true;
        }
    }
    QVERIFY(foundEnglishUnknown);
    AppTranslator::apply(QStringLiteral("ru"));
    QApplication::processEvents();

    backToAlbums->click();
    QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(albumsView));

    modeCombo->setCurrentIndex(0);
    QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(tracksView));
    QSettings().remove(QStringLiteral("library/viewMode"));
}

void GuiTest::albumActivationReplacesQueueWithAlbumTracks() {
    QSettings().remove(QStringLiteral("library/viewMode"));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString musicDir = dir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/strangers.wav"),
                           "Strangers", "Portishead", "Dummy", 3));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/mysterons.wav"),
                           "Mysterons", "Portishead", "Dummy", 1));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/sour_times.wav"),
                           "Sour Times", "Portishead, Guest", "Dummy", 2));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/teardrop.wav"),
                           "Teardrop", "Massive Attack", "Mezzanine", 1));

    MusicLibrary library;
    library.scan(pathFromDb(musicDir));
    QCOMPARE(static_cast<int>(library.tracks().size()), 4);

    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);
    window.resize(900, 600);
    window.show();
    QTest::qWait(20);

    auto* panel = window.findChild<LibraryPanel*>();
    QVERIFY(panel != nullptr);
    auto* modeCombo =
        panel->findChild<QComboBox*>(QStringLiteral("catalogViewModeCombo"));
    auto* albumsView =
        panel->findChild<QListWidget*>(QStringLiteral("libraryAlbumsView"));
    auto* albumTracksView =
        panel->findChild<QTableView*>(QStringLiteral("libraryAlbumTracksView"));
    auto* playAlbum =
        panel->findChild<QPushButton*>(QStringLiteral("playAlbumButton"));
    QVERIFY(modeCombo != nullptr);
    QVERIFY(albumsView != nullptr);
    QVERIFY(albumTracksView != nullptr);
    QVERIFY(playAlbum != nullptr);

    modeCombo->setCurrentIndex(1);
    QListWidgetItem* dummyAlbum = nullptr;
    for (int i = 0; i < albumsView->count(); ++i) {
        if (albumsView->item(i)->text().contains(QStringLiteral("Dummy"))) {
            dummyAlbum = albumsView->item(i);
            break;
        }
    }
    QVERIFY(dummyAlbum != nullptr);
    emit albumsView->itemClicked(dummyAlbum);

    // Открытие альбома показывает все треки и не трогает очередь.
    QCOMPARE(queue.size(), 0);
    QCOMPARE(albumTracksView->model()->rowCount(), 3);
    QCOMPARE(albumTracksView->model()->index(0, 1).data(Qt::DisplayRole).toString(),
             QStringLiteral("Mysterons"));
    QCOMPARE(albumTracksView->model()->index(1, 1).data(Qt::DisplayRole).toString(),
             QStringLiteral("Sour Times"));
    QCOMPARE(albumTracksView->model()->index(2, 1).data(Qt::DisplayRole).toString(),
             QStringLiteral("Strangers"));

    // Выбор второго трека ставит в очередь с него и до конца альбома.
    QVERIFY(activateCatalogRow(albumTracksView, QStringLiteral("Sour Times")));
    QCOMPARE(queue.size(), 2);
    QCOMPARE(queue.currentIndex(), 0);
    QCOMPARE(queue.at(0).title, QStringLiteral("Sour Times"));
    QCOMPARE(queue.at(1).title, QStringLiteral("Strangers"));

    // Кнопка «Играть» запускает весь альбом с первого трека.
    playAlbum->click();
    QCOMPARE(queue.size(), 3);
    QCOMPARE(queue.currentIndex(), 0);
    QCOMPARE(queue.at(0).title, QStringLiteral("Mysterons"));
    QCOMPARE(queue.at(1).title, QStringLiteral("Sour Times"));
    QCOMPARE(queue.at(2).title, QStringLiteral("Strangers"));
    QSettings().remove(QStringLiteral("library/viewMode"));
}

void GuiTest::playlistPanelAddsFilesAndQueuesTrack() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString one = writeAudioFile(dir, QStringLiteral("one.mp3"));
    const QString two = writeAudioFile(dir, QStringLiteral("two.flac"));
    QVERIFY(!one.isEmpty());
    QVERIFY(!two.isEmpty());

    PlaylistStore store;
    QVERIFY(store.create(QStringLiteral("Вечер")));
    PlaylistsPanel panel(store);
    QListWidget* playlists = childList(panel, "playlistsList");
    QListWidget* tracks = childList(panel, "playlistTracksList");
    auto* add = panel.findChild<QPushButton*>(QStringLiteral("addTracksButton"));
    auto* play = panel.findChild<QPushButton*>(QStringLiteral("playPlaylistButton"));
    QVERIFY(playlists != nullptr);
    QVERIFY(tracks != nullptr);
    QVERIFY(add != nullptr);
    QVERIFY(play != nullptr);

    playlists->setCurrentRow(0);
    QVERIFY(add->isEnabled());
    QVERIFY(!play->isEnabled());  // пустой список наполнить можно, играть — нет

    panel.addFiles({one, two});
    const PlaylistStore::Entry* entry = store.find(QStringLiteral("Вечер"));
    QVERIFY(entry != nullptr);
    QCOMPARE(entry->playlist->size(), 2);
    QCOMPARE(tracks->count(), 2);
    QVERIFY(playlists->item(0)->text().contains(QStringLiteral("Треков: 2")));
    QVERIFY(play->isEnabled());

    playlists->setCurrentRow(-1);
    QVERIFY(!add->isEnabled());
    panel.addFiles({one});
    QCOMPARE(entry->playlist->size(), 2);

    playlists->setCurrentRow(0);
    QVERIFY(add->isEnabled());

    panel.resize(900, 500);
    panel.show();
    QTest::qWait(20);

    QSignalSpy queued(&panel, &PlaylistsPanel::trackQueueRequested);
    const QPoint pos = tracks->visualItemRect(tracks->item(1)).center();
    QVERIFY(chooseMenuItem(tracks->viewport(), pos, QStringLiteral("Добавить в очередь")));
    QCOMPARE(queued.count(), 1);
    QCOMPARE(queued.at(0).at(0).toString(), QStringLiteral("Вечер"));
    QCOMPARE(queued.at(0).at(1).toInt(), 1);
}

void GuiTest::playlistPanelDeletesTracksAndPlaylists() {
    PlaylistStore store;
    QVERIFY(store.create(QStringLiteral("Вечер")));
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), makeTrack(QStringLiteral("a"))));
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), makeTrack(QStringLiteral("b"))));
    QVERIFY(store.create(QStringLiteral("Утро")));
    QVERIFY(store.addTrack(QStringLiteral("Утро"), makeTrack(QStringLiteral("c"))));

    PlaylistsPanel panel(store);
    QListWidget* playlists = childList(panel, "playlistsList");
    QListWidget* tracks = childList(panel, "playlistTracksList");
    auto* deletePlaylist =
        panel.findChild<QPushButton*>(QStringLiteral("deletePlaylistButton"));
    auto* deleteTrack =
        panel.findChild<QPushButton*>(QStringLiteral("deleteTrackButton"));
    QVERIFY(playlists != nullptr);
    QVERIFY(tracks != nullptr);
    QVERIFY(deletePlaylist != nullptr);
    QVERIFY(deleteTrack != nullptr);

    QCOMPARE(playlists->count(), 2);
    QCOMPARE(tracks->count(), 2);
    QVERIFY(deletePlaylist->isEnabled());
    QVERIFY(!deleteTrack->isEnabled());  // трек ещё не выбран

    tracks->setCurrentRow(1);
    QVERIFY(deleteTrack->isEnabled());
    deleteTrack->click();
    const PlaylistStore::Entry* evening = store.find(QStringLiteral("Вечер"));
    QVERIFY(evening != nullptr);
    QCOMPARE(evening->playlist->size(), 1);
    QCOMPARE(evening->playlist->at(0).title, QStringLiteral("a"));
    QCOMPARE(tracks->count(), 1);
    QVERIFY(playlists->item(0)->text().contains(QStringLiteral("Треков: 1")));
    QVERIFY(!deleteTrack->isEnabled());

    playlists->setCurrentRow(1);
    QCOMPARE(tracks->count(), 1);
    deletePlaylist->click();
    QVERIFY(store.find(QStringLiteral("Утро")) == nullptr);
    QCOMPARE(playlists->count(), 1);
    QCOMPARE(playlists->currentRow(), 0);
    QCOMPARE(tracks->count(), 1);
    QVERIFY(tracks->item(0)->text().contains(QStringLiteral("a")));
}

void GuiTest::mainWindowDoesNotRestoreLibraryAsQueue() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(!writeAudioFile(dir, QStringLiteral("start.mp3")).isEmpty());

    MusicLibrary library;
    library.scan(std::filesystem::u8path(dir.path().toStdString()));
    QCOMPARE(static_cast<int>(library.tracks().size()), 1);

    Playlist queue;
    AudioEngine engine;
    PlaylistStore store;
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);

    QCOMPARE(queue.size(), 0);
    QCOMPARE(queue.currentIndex(), -1);

    QueuePanel* queuePanel = window.findChild<QueuePanel*>();
    QVERIFY(queuePanel != nullptr);
    auto* empty = queuePanel->findChild<QLabel*>(QStringLiteral("queueEmptyLabel"));
    QListWidget* list = childList(*queuePanel, "queueList");
    QVERIFY(empty != nullptr);
    QVERIFY(list != nullptr);
    QVERIFY(!empty->isHidden());
    QVERIFY(list->isHidden());
}

void GuiTest::playingPlaylistReplacesPreviousQueue() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString oldFile = writeAudioFile(dir, QStringLiteral("old.mp3"));
    const QString newA = writeAudioFile(dir, QStringLiteral("new-a.mp3"));
    const QString newB = writeAudioFile(dir, QStringLiteral("new-b.mp3"));
    QVERIFY(!oldFile.isEmpty());
    QVERIFY(!newA.isEmpty());
    QVERIFY(!newB.isEmpty());

    MusicLibrary library;
    Playlist queue;
    queue.add(makeTrackFromFile(oldFile));
    queue.setCurrentIndex(0);

    PlaylistStore store;
    QVERIFY(store.create(QStringLiteral("Вечер")));
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), makeTrackFromFile(newA)));
    QVERIFY(store.addTrack(QStringLiteral("Вечер"), makeTrackFromFile(newB)));

    AudioEngine engine;
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);

    PlaylistsPanel* panel = window.findChild<PlaylistsPanel*>();
    QVERIFY(panel != nullptr);
    QListWidget* playlists = childList(*panel, "playlistsList");
    auto* play = panel->findChild<QPushButton*>(QStringLiteral("playPlaylistButton"));
    QVERIFY(playlists != nullptr);
    QVERIFY(play != nullptr);

    playlists->setCurrentRow(0);
    play->click();

    QCOMPARE(queue.size(), 2);
    QCOMPARE(queue.currentIndex(), 0);
    QVERIFY(queue.at(0).path == std::filesystem::u8path(newA.toStdString()));
    QVERIFY(queue.at(1).path == std::filesystem::u8path(newB.toStdString()));
    for (int i = 0; i < queue.size(); ++i) {
        QVERIFY(queue.at(i).path != std::filesystem::u8path(oldFile.toStdString()));
    }
}

void GuiTest::activatingCatalogTrackBuildsAndShufflesQueue() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    for (const char* name : {"a.mp3", "b.mp3", "c.mp3", "d.mp3"}) {
        QVERIFY(!writeAudioFile(dir, QString::fromLatin1(name)).isEmpty());
    }

    MusicLibrary library;
    library.scan(std::filesystem::u8path(dir.path().toStdString()));
    QCOMPARE(static_cast<int>(library.tracks().size()), 4);

    Playlist queue;
    AudioEngine engine;
    PlaylistStore store;
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);
    window.show();
    QTest::qWait(50);

    LibraryPanel* libraryPanel = window.findChild<LibraryPanel*>();
    QVERIFY(libraryPanel != nullptr);
    QTableView* view = libraryPanel->findChild<QTableView*>();
    QVERIFY(view != nullptr);
    QCOMPARE(view->model()->rowCount(), 4);

    const auto pathOf = [&dir](const char* name) {
        const auto raw = std::filesystem::u8path(dir.filePath(QString::fromLatin1(name)).toStdString());
        std::error_code ec;
        const auto canonical = std::filesystem::weakly_canonical(raw, ec);
        return ec ? raw : canonical;
    };
    const auto tailNames = [&queue] {
        QStringList names;
        for (int i = 1; i < queue.size(); ++i) {
            names << QString::fromStdString(queue.at(i).path.filename().u8string());
        }
        names.sort();
        return names;
    };

    // Активация в каталоге заменяет очередь: выбранный трек и все следующие.
    QVERIFY(activateCatalogRow(view, QStringLiteral("b")));
    QCOMPARE(queue.size(), 3);
    QCOMPARE(queue.currentIndex(), 0);
    QVERIFY(queue.at(0).path == pathOf("b.mp3"));
    QVERIFY(queue.at(1).path == pathOf("c.mp3"));
    QVERIFY(queue.at(2).path == pathOf("d.mp3"));

    // Shuffle оставляет выбранный трек первым, остальные перемешивает.
    queue.setShuffle(true);
    QVERIFY(activateCatalogRow(view, QStringLiteral("a")));
    QCOMPARE(queue.size(), 4);
    QCOMPARE(queue.currentIndex(), 0);
    QVERIFY(queue.at(0).path == pathOf("a.mp3"));
    QCOMPARE(tailNames(), QStringList({QStringLiteral("b.mp3"), QStringLiteral("c.mp3"),
                                       QStringLiteral("d.mp3")}));

    // Выключение shuffle возвращает исходный порядок.
    queue.setShuffle(false);
    QCOMPARE(queue.size(), 4);
    QCOMPARE(queue.currentIndex(), 0);
    QVERIFY(queue.at(0).path == pathOf("a.mp3"));
    QVERIFY(queue.at(1).path == pathOf("b.mp3"));
    QVERIFY(queue.at(2).path == pathOf("c.mp3"));
    QVERIFY(queue.at(3).path == pathOf("d.mp3"));
}

void GuiTest::shufflePrevReturnsPreviouslyPlayedTracks() {
    AudioEngine engine;
    Playlist playlist;
    ControlPanel panel(engine, playlist);
    for (const char* title : {"a", "b", "c"}) {
        playlist.add(makeTrack(QString::fromLatin1(title)));
    }
    playlist.setCurrentIndex(0);
    playlist.setShuffle(true);

    panel.next();
    const int first = playlist.currentIndex();
    QVERIFY(first != 0);
    panel.next();
    const int second = playlist.currentIndex();
    QVERIFY(second != first);

    // prev() идет по фактически проигранным трекам, а не по индексам.
    panel.prev();
    QCOMPARE(playlist.currentIndex(), first);
    panel.prev();
    QCOMPARE(playlist.currentIndex(), 0);

    // Прямой выбор строки очереди тоже попадает в историю.
    playlist.setCurrentIndex(2);
    panel.prev();
    QCOMPARE(playlist.currentIndex(), 0);
}

void GuiTest::shuffleNextFollowsVisibleQueueOrder() {
    AudioEngine engine;
    Playlist playlist;
    ControlPanel panel(engine, playlist);
    for (const char* title : {"a", "b", "c", "d"}) {
        playlist.add(makeTrack(QString::fromLatin1(title)));
    }
    playlist.setCurrentIndex(0);
    playlist.setShuffle(true);

    for (int expected = 1; expected < playlist.size(); ++expected) {
        panel.next();
        QCOMPARE(playlist.currentIndex(), expected);
    }
    panel.next();
    QCOMPARE(playlist.currentIndex(), 0);  // ручной next заворачивает
}

void GuiTest::shuffleAutoAdvanceStopsAtEnd() {
    AudioEngine engine;
    Playlist playlist;
    ControlPanel panel(engine, playlist);
    for (const char* title : {"a", "b", "c"}) {
        playlist.add(makeTrack(QString::fromLatin1(title)));
    }
    playlist.setCurrentIndex(0);
    playlist.setShuffle(true);

    QVERIFY(QMetaObject::invokeMethod(&engine, "mediaFinished", Qt::DirectConnection));
    QCOMPARE(playlist.currentIndex(), 1);

    playlist.setCurrentIndex(playlist.size() - 1);
    QVERIFY(QMetaObject::invokeMethod(&engine, "mediaFinished", Qt::DirectConnection));
    QCOMPARE(playlist.currentIndex(), playlist.size() - 1);
    QVERIFY(!engine.isPlaying());

    playlist.setRepeat(Playlist::Repeat::Playlist);
    QVERIFY(QMetaObject::invokeMethod(&engine, "mediaFinished", Qt::DirectConnection));
    QCOMPARE(playlist.currentIndex(), 0);
}

void GuiTest::libraryStatisticsDialogShowsPeriodStats() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QSettings().remove(QStringLiteral("library/folder"));

    const QString musicDir = dir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/alpha.wav"), "Alpha", "Band A", "LP"));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/beta.wav"), "Beta", "Band B", "LP"));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/gamma.wav"), "Gamma", "Band C", "LP"));

    Database db(QStringLiteral("gui-stats-dialog-db"));
    QVERIFY(db.open(dir.filePath(QStringLiteral("library.db"))));
    QVERIFY(db.migrate());
    MusicLibrary library(db);
    library.scan(pathFromDb(musicDir));

    const Track* alpha = nullptr;
    const Track* beta = nullptr;
    const Track* gamma = nullptr;
    for (const Track& track : library.tracks()) {
        if (track.title == QStringLiteral("Alpha")) alpha = &track;
        if (track.title == QStringLiteral("Beta")) beta = &track;
        if (track.title == QStringLiteral("Gamma")) gamma = &track;
    }
    QVERIFY(alpha != nullptr);
    QVERIFY(beta != nullptr);
    QVERIFY(gamma != nullptr);

    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY(stats.isReady());
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    constexpr qint64 kDayMs = 24LL * 60 * 60 * 1000;
    for (int i = 0; i < 3; ++i) {
        stats.recordPlay(*alpha, 60'000, now - i * 60'000);  // 3 мин за неделю
    }
    stats.recordPlay(*beta, 120'000, now - 10 * kDayMs);       // 2 мин 10 дней назад
    stats.recordPlay(*gamma, 15'000, now - 40 * kDayMs);       // 15 с 40 дней назад

    StatisticsDialog dialog(stats, library);
    auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("statisticsTabs"));
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->count(), 3);
    QCOMPARE(tabs->tabText(0), QStringLiteral("Неделя"));
    QCOMPARE(tabs->tabText(1), QStringLiteral("Месяц"));
    QCOMPARE(tabs->tabText(2), QStringLiteral("Год"));

    auto* weekPage = dialog.findChild<QWidget*>(QStringLiteral("statisticsWeekPage"));
    auto* monthPage = dialog.findChild<QWidget*>(QStringLiteral("statisticsMonthPage"));
    auto* yearPage = dialog.findChild<QWidget*>(QStringLiteral("statisticsYearPage"));
    QVERIFY(weekPage != nullptr);
    QVERIFY(monthPage != nullptr);
    QVERIFY(yearPage != nullptr);

    auto* weekTotal = weekPage->findChild<QLabel*>(QStringLiteral("statsTotalTimeLabel"));
    auto* weekTracks = weekPage->findChild<QListWidget*>(QStringLiteral("statsTopTracksList"));
    auto* weekArtists = weekPage->findChild<QListWidget*>(QStringLiteral("statsTopArtistsList"));
    QVERIFY(weekTotal != nullptr);
    QVERIFY(weekTracks != nullptr);
    QVERIFY(weekArtists != nullptr);
    QVERIFY(weekTotal->text().contains(QStringLiteral("3 мин")));
    QCOMPARE(weekTracks->count(), 1);
    QVERIFY(weekTracks->item(0)->text().contains(QStringLiteral("Alpha — Band A")));
    QCOMPARE(weekArtists->count(), 1);
    QVERIFY(weekArtists->item(0)->text().contains(QStringLiteral("Band A")));

    auto* monthTotal = monthPage->findChild<QLabel*>(QStringLiteral("statsTotalTimeLabel"));
    auto* monthTracks = monthPage->findChild<QListWidget*>(QStringLiteral("statsTopTracksList"));
    auto* monthArtists = monthPage->findChild<QListWidget*>(QStringLiteral("statsTopArtistsList"));
    QVERIFY(monthTotal != nullptr);
    QVERIFY(monthTracks != nullptr);
    QVERIFY(monthArtists != nullptr);
    QVERIFY(monthTotal->text().contains(QStringLiteral("5 мин")));
    QCOMPARE(monthTracks->count(), 2);
    QVERIFY(monthTracks->item(0)->text().contains(QStringLiteral("Alpha — Band A")));
    QVERIFY(monthTracks->item(1)->text().contains(QStringLiteral("Beta — Band B")));
    QCOMPARE(monthArtists->count(), 2);
    QVERIFY(monthArtists->item(0)->text().contains(QStringLiteral("Band A")));
    QVERIFY(monthArtists->item(1)->text().contains(QStringLiteral("Band B")));

    // За год попадает как минимум всё, что было за месяц.
    auto* yearTracks = yearPage->findChild<QListWidget*>(QStringLiteral("statsTopTracksList"));
    auto* yearArtists = yearPage->findChild<QListWidget*>(QStringLiteral("statsTopArtistsList"));
    QVERIFY(yearTracks != nullptr);
    QVERIFY(yearArtists != nullptr);
    QVERIFY(yearTracks->count() >= 2);
    QVERIFY(yearTracks->item(0)->text().contains(QStringLiteral("Alpha — Band A")));
    QVERIFY(yearArtists->item(0)->text().contains(QStringLiteral("Band A")));

    // Кнопка «Статистика» в шапке каталога: того же размера, что и выпадающий список.
    LibraryPanel panel(library);
    panel.resize(800, 400);
    panel.show();
    QCoreApplication::processEvents();
    auto* statsButton = panel.findChild<QPushButton*>(QStringLiteral("libraryStatsButton"));
    auto* viewCombo = panel.findChild<QComboBox*>(QStringLiteral("catalogViewModeCombo"));
    QVERIFY(statsButton != nullptr);
    QVERIFY(viewCombo != nullptr);
    QCOMPARE(statsButton->text(), QStringLiteral("Статистика"));
    QCOMPARE(statsButton->width(), viewCombo->width());
    QCOMPARE(statsButton->height(), viewCombo->height());
    QSignalSpy statsSpy(&panel, &LibraryPanel::statisticsRequested);
    statsButton->click();
    QCOMPARE(statsSpy.count(), 1);

    // Если трека нет в библиотеке, показываем имя файла без расширения.
    ListeningStats outsideStats(
        pathFromDb(dir.filePath(QStringLiteral("stats-outside.db"))));
    QVERIFY(outsideStats.isReady());
    Track outsideTrack;
    outsideTrack.path = pathFromDb(QStringLiteral("/music/9mice - ALASKA.mp3"));
    outsideTrack.title = QStringLiteral("ALASKA");
    outsideTrack.artist = QStringLiteral("9mice");
    outsideTrack.durationMs = 180'000;
    outsideStats.recordPlay(outsideTrack, 60'000);
    StatisticsDialog outsideDialog(outsideStats, library);
    auto* outsidePage =
        outsideDialog.findChild<QWidget*>(QStringLiteral("statisticsWeekPage"));
    QVERIFY(outsidePage != nullptr);
    auto* outsideTracks =
        outsidePage->findChild<QListWidget*>(QStringLiteral("statsTopTracksList"));
    QVERIFY(outsideTracks != nullptr);
    QCOMPARE(outsideTracks->count(), 1);
    QVERIFY(outsideTracks->item(0)->text().contains(QStringLiteral("9mice - ALASKA")));
    QVERIFY(!outsideTracks->item(0)->text().contains(QStringLiteral(".mp3")));

    // MainWindow по нажатию открывает диалог статистики.
    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    MainWindow window(engine, library, queue, store, stats);
    auto* windowStatsButton =
        window.findChild<QPushButton*>(QStringLiteral("libraryStatsButton"));
    QVERIFY(windowStatsButton != nullptr);
    bool dialogOpened = false;
    QTimer::singleShot(0, [&dialogOpened] {
        if (auto* modal = qobject_cast<StatisticsDialog*>(QApplication::activeModalWidget())) {
            dialogOpened = true;
            modal->reject();
        }
    });
    windowStatsButton->click();
    QVERIFY(dialogOpened);
}

void GuiTest::lyricsServiceUpdatesLyricsPanel() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = writeAudioFile(dir, QStringLiteral("roads.mp3"));
    QVERIFY(!file.isEmpty());

    LyricsService lyrics(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    lyrics.client().setHttpHandler([](const QUrl&, int, auto done) {
        HttpReply reply;
        reply.status = 200;
        reply.body = QByteArrayLiteral(R"({"id":7,"plainLyrics":"Line 1\nLine 2"})");
        QTimer::singleShot(0, [done = std::move(done), reply]() { done(reply); });
    });

    MusicLibrary library;
    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    MainWindow window(engine, library, queue, store, stats, &lyrics, nullptr);

    auto* lyricsEdit = window.findChild<QTextEdit*>(QStringLiteral("lyricsTextEdit"));
    QVERIFY(lyricsEdit != nullptr);

    Track track = makeTrackFromFile(file);
    track.title = QStringLiteral("Roads");
    track.artist = QStringLiteral("Portishead");
    track.durationMs = 180'000;
    queue.add(track);
    queue.setCurrentIndex(0);

    QTRY_COMPARE(lyricsEdit->toPlainText(), QStringLiteral("Line 1\nLine 2"));

    queue.clear();
    QCOMPARE(lyricsEdit->toPlainText(), QString());
}

void GuiTest::syncedLyricsHighlightsAndSeeksOnClick() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = writeAudioFile(dir, QStringLiteral("synced.mp3"));
    QVERIFY(!file.isEmpty());

    LyricsService lyrics(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    lyrics.client().setHttpHandler([](const QUrl&, int, auto done) {
        HttpReply reply;
        reply.status = 200;
        reply.body = QByteArrayLiteral(
            R"({"id":9,"plainLyrics":"First\nSecond\nThird","syncedLyrics":"[00:05.00] First\n[00:12.50] Second\n[00:20.00] Third"})");
        QTimer::singleShot(0, [done = std::move(done), reply]() { done(reply); });
    });

    MusicLibrary library;
    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    MainWindow window(engine, library, queue, store, stats, &lyrics, nullptr);

    auto* lyricsPanel = window.findChild<LyricsPanel*>();
    auto* syncedList = window.findChild<QListWidget*>(QStringLiteral("syncedLyricsList"));
    QVERIFY(lyricsPanel != nullptr);
    QVERIFY(syncedList != nullptr);

    Track track = makeTrackFromFile(file);
    track.title = QStringLiteral("Synced");
    track.artist = QStringLiteral("Artist");
    track.durationMs = 180'000;
    queue.add(track);
    queue.setCurrentIndex(0);

    QTRY_COMPARE(syncedList->count(), 3);
    QCOMPARE(syncedList->item(0)->text(), QStringLiteral("First"));
    QCOMPARE(syncedList->item(1)->text(), QStringLiteral("Second"));
    QCOMPARE(syncedList->item(2)->text(), QStringLiteral("Third"));

    lyricsPanel->setPositionMs(13000);
    QVERIFY(!syncedList->item(0)->font().bold());
    QVERIFY(syncedList->item(1)->font().bold());
    QVERIFY(!syncedList->item(2)->font().bold());

    QSignalSpy seekSpy(lyricsPanel, &LyricsPanel::seekRequested);
    emit syncedList->itemClicked(syncedList->item(2));
    QCOMPARE(seekSpy.count(), 1);
    QCOMPARE(seekSpy.at(0).at(0).toLongLong(), qint64(20000));
}

void GuiTest::syncedLyricsOffsetShiftsHighlightAndSeeks() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = writeAudioFile(dir, QStringLiteral("synced-offset.mp3"));
    QVERIFY(!file.isEmpty());

    // Смещение из QSettings должно примениться к панели при создании окна.
    QSettings().setValue(QStringLiteral("lyrics/syncOffsetMs"), 500);

    LyricsService lyrics(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    lyrics.client().setHttpHandler([](const QUrl&, int, auto done) {
        HttpReply reply;
        reply.status = 200;
        reply.body = QByteArrayLiteral(
            R"({"id":10,"plainLyrics":"First\nSecond\nThird","syncedLyrics":"[00:05.00] First\n[00:12.50] Second\n[00:20.00] Third"})");
        QTimer::singleShot(0, [done = std::move(done), reply]() { done(reply); });
    });

    MusicLibrary library;
    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    MainWindow window(engine, library, queue, store, stats, &lyrics, nullptr);

    auto* lyricsPanel = window.findChild<LyricsPanel*>();
    auto* syncedList = window.findChild<QListWidget*>(QStringLiteral("syncedLyricsList"));
    QVERIFY(lyricsPanel != nullptr);
    QVERIFY(syncedList != nullptr);
    QCOMPARE(lyricsPanel->syncOffsetMs(), qint64(500));

    Track track = makeTrackFromFile(file);
    track.title = QStringLiteral("Synced offset");
    track.artist = QStringLiteral("Artist");
    track.durationMs = 180'000;
    queue.add(track);
    queue.setCurrentIndex(0);
    QTRY_COMPARE(syncedList->count(), 3);

    // Смещение +500 мс: строка «Second» (12,5 с) активна уже на 12,0 с трека.
    lyricsPanel->setPositionMs(12000);
    QVERIFY(!syncedList->item(0)->font().bold());
    QVERIFY(syncedList->item(1)->font().bold());
    QVERIFY(!syncedList->item(2)->font().bold());

    // Клик по строке перематывает с учётом смещения: 20 000 - 500 = 19 500.
    QSignalSpy seekSpy(lyricsPanel, &LyricsPanel::seekRequested);
    emit syncedList->itemClicked(syncedList->item(2));
    QCOMPARE(seekSpy.count(), 1);
    QCOMPARE(seekSpy.at(0).at(0).toLongLong(), qint64(19500));

    auto* earlier = window.findChild<QAction*>(QStringLiteral("lyricsEarlierAction"));
    auto* reset = window.findChild<QAction*>(QStringLiteral("lyricsResetOffsetAction"));
    QVERIFY(earlier != nullptr);
    QVERIFY(reset != nullptr);
    QVERIFY(reset->isEnabled());

    earlier->trigger();
    QCOMPARE(lyricsPanel->syncOffsetMs(), qint64(1000));
    QCOMPARE(QSettings().value(QStringLiteral("lyrics/syncOffsetMs")).toInt(), 1000);

    reset->trigger();
    QCOMPARE(lyricsPanel->syncOffsetMs(), qint64(0));
    QCOMPARE(QSettings().value(QStringLiteral("lyrics/syncOffsetMs")).toInt(), 0);
    QVERIFY(!reset->isEnabled());

    // Без смещения клик ведёт точно к метке строки.
    seekSpy.clear();
    emit syncedList->itemClicked(syncedList->item(2));
    QCOMPARE(seekSpy.count(), 1);
    QCOMPARE(seekSpy.at(0).at(0).toLongLong(), qint64(20000));

    QSettings().remove(QStringLiteral("lyrics/syncOffsetMs"));
}

void GuiTest::musicBrainzUpdatesRecommendationsApiText() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString musicDir = dir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir));
    const QString wavPath = musicDir + QStringLiteral("/roads.wav");
    QVERIFY(writeTaggedWav(wavPath, "Roads", "Portishead", "Dummy"));

    Database db(QStringLiteral("gui-mb-test-db"));
    QVERIFY(db.open(dir.filePath(QStringLiteral("library.db"))));
    QVERIFY(db.migrate());

    MusicLibrary library(db);
    library.scan(pathFromDb(musicDir));
    QCOMPARE(static_cast<int>(library.tracks().size()), 1);

    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    ApiCache cache(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    FakeApiHttpClient http;
    MusicBrainzClient musicBrainz(&http, nullptr, &cache);

    MainWindow window(engine, library, queue, store, stats, nullptr, &musicBrainz);

    auto* refreshApi = window.findChild<QPushButton*>(QStringLiteral("refreshApiButton"));
    auto* apiText = window.findChild<QTextEdit*>(QStringLiteral("recommendationsApiText"));
    QVERIFY(refreshApi != nullptr);
    QVERIFY(apiText != nullptr);

    refreshApi->click();

    QTRY_VERIFY(apiText->toPlainText().contains(QStringLiteral("Third")));
    const QString text = apiText->toPlainText();
    QVERIFY(text.contains(QStringLiteral("Portishead")));
    QVERIFY(text.contains(QStringLiteral("trip hop")));
    QVERIFY(!text.contains(QStringLiteral("Dummy")));
}

void GuiTest::musicBrainzAndListenBrainzShowSimilarAndSideProjects() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString musicDir = dir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/roads.wav"),
                           "Roads", "Portishead", "Dummy"));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/teardrop.wav"),
                           "Teardrop", "Massive Attack", "Mezzanine"));

    Database db(QStringLiteral("gui-mb-lb-test-db"));
    QVERIFY(db.open(dir.filePath(QStringLiteral("library.db"))));
    QVERIFY(db.migrate());

    MusicLibrary library(db);
    library.scan(pathFromDb(musicDir));
    QCOMPARE(static_cast<int>(library.tracks().size()), 2);

    Playlist queue;
    PlaylistStore store;
    store.ensureRecommended();
    AudioEngine engine;
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    RecommendationService recommendations(library, stats);

    // Seed stats with Portishead so seedArtist is deterministic regardless of scan order.
    const Track* roadsTrack = nullptr;
    for (const Track& t : library.tracks()) {
        if (t.artist == QStringLiteral("Portishead")) {
            roadsTrack = &t;
            break;
        }
    }
    QVERIFY(roadsTrack != nullptr);
    stats.recordPlay(*roadsTrack, 120'000);

    class RichMbHttpClient : public IHttpClient {
    public:
        void get(const QUrl& url, const QHash<QString, QString>&,
                 std::function<void(const HttpResult&)> done) override {
            HttpResult result;
            result.status = 200;
            const QString path = url.path();
            if (path == QStringLiteral("/ws/2/release-group/")) {
                result.body = QByteArrayLiteral(
                    R"({"release-groups":[)"
                    R"({"id":"rg1","title":"Dummy","primary-type":"Album","first-release-date":"1994-08-22"},)"
                    R"({"id":"rg2","title":"Third","primary-type":"Album","first-release-date":"2008-04-28"}]})");
            } else if (path == QStringLiteral("/ws/2/artist/mbid-1")) {
                result.body = QByteArrayLiteral(
                    R"({"id":"mbid-1","name":"Portishead","type":"Group",)"
                    R"("genres":[{"name":"trip hop","count":10}],)"
                    R"("relations":[{"type":"member of band","direction":"backward","ended":false,)"
                    R"("artist":{"id":"mem-geoff","name":"Geoff Barrow","type":"Person"}}]})");
            } else if (path == QStringLiteral("/ws/2/artist/mem-geoff")) {
                result.body = QByteArrayLiteral(
                    R"({"id":"mem-geoff","name":"Geoff Barrow","type":"Person",)"
                    R"("relations":[{"type":"member of band","direction":"forward",)"
                    R"("artist":{"id":"sp-beak","name":"Beak>","type":"Group"}}]})");
            } else {
                result.body = QByteArrayLiteral(
                    R"({"artists":[{"id":"mbid-1","name":"Portishead","score":100,"type":"Group","country":"GB"}]})");
            }
            QTimer::singleShot(0, [done = std::move(done), result]() { done(result); });
        }
        void cancel() override {}
    };

    class RichLbHttpClient : public IHttpClient {
    public:
        void get(const QUrl& url, const QHash<QString, QString>&,
                 std::function<void(const HttpResult&)> done) override {
            HttpResult result;
            result.status = 200;
            const QString path = url.path();
            if (path == QStringLiteral("/1/lb-radio/artist/mbid-1")) {
                result.body = QByteArrayLiteral(
                    R"({"sim-ma":[{"recording_mbid":"r1","similar_artist_mbid":"sim-ma",)"
                    R"("similar_artist_name":"Massive Attack","total_listen_count":1000}]})");
            } else if (path == QStringLiteral("/1/popularity/top-release-groups-for-artist/sim-ma")) {
                result.body = QByteArrayLiteral(
                    R"([{"release_group_mbid":"rg-m","total_listen_count":900,)"
                    R"("release_group":{"name":"Blue Lines","type":"Album","date":"1991-04-08"}}])");
            } else if (path == QStringLiteral("/1/popularity/top-recordings-for-artist/sim-ma")) {
                result.body = QByteArrayLiteral(
                    R"([{"recording_mbid":"rec-a","recording_name":"Angel",)"
                    R"("release_name":"Mezzanine","total_listen_count":800}])");
            }
            QTimer::singleShot(0, [done = std::move(done), result]() { done(result); });
        }
        void cancel() override {}
    };

    ApiCache cache(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    RichMbHttpClient mbHttp;
    RichLbHttpClient lbHttp;
    MusicBrainzClient musicBrainz(&mbHttp, nullptr, &cache);
    ListenBrainzClient listenBrainz(&lbHttp, nullptr, &cache);

    MainWindow window(engine, library, queue, store, stats, nullptr,
                      &musicBrainz, &listenBrainz, &recommendations);

    auto* refreshApi = window.findChild<QPushButton*>(QStringLiteral("refreshApiButton"));
    auto* apiText = window.findChild<QTextEdit*>(QStringLiteral("recommendationsApiText"));
    QVERIFY(refreshApi != nullptr);
    QVERIFY(apiText != nullptr);

    refreshApi->click();

    QTRY_VERIFY(apiText->toPlainText().contains(QStringLiteral("Beak>")) &&
                apiText->toPlainText().contains(QStringLiteral("Angel")));

    const QString text = apiText->toPlainText();
    QVERIFY(text.contains(QStringLiteral("Portishead")));
    QVERIFY(text.contains(QStringLiteral("trip hop")));
    QVERIFY(text.contains(QStringLiteral("Third")));
    QVERIFY(text.contains(QStringLiteral("Massive Attack [в библиотеке]")));
    QVERIFY(text.contains(QStringLiteral("Blue Lines (1991)")));
    QVERIFY(text.contains(QStringLiteral("Angel")));
    QVERIFY(text.contains(QStringLiteral("Beak> — сайд-проект (Geoff Barrow)")));

    bool foundMassiveInSimilarShelf = false;
    for (const RecommendationShelf& shelf : recommendations.shelves()) {
        if (shelf.id != QStringLiteral("similar")) continue;
        for (const RecommendationItem& item : shelf.items) {
            if (item.track.artist == QStringLiteral("Massive Attack")) {
                foundMassiveInSimilarShelf = true;
                break;
            }
        }
    }
    QVERIFY(foundMassiveInSimilarShelf);
}

void GuiTest::languageSwitchTranslatesUiAndPersists() {
    QSettings().clear();
    MusicLibrary library;
    Playlist queue;
    PlaylistStore store;
    store.ensureRecommended();
    AudioEngine engine;
    ListeningStats stats;

    MainWindow window(engine, library, queue, store, stats);

    auto* enAction = window.findChild<QAction*>(QStringLiteral("languageEnAction"));
    auto* ruAction = window.findChild<QAction*>(QStringLiteral("languageRuAction"));
    QVERIFY(enAction != nullptr);
    QVERIFY(ruAction != nullptr);
    QVERIFY(ruAction->isChecked());

    const auto menuTitles = [&window] {
        QStringList titles;
        for (QAction* action : window.menuBar()->actions()) {
            titles << action->text();
        }
        return titles;
    };

    enAction->trigger();
    QCOMPARE(QSettings().value(QStringLiteral("personalization/language")).toString(),
             QStringLiteral("en"));
    QCOMPARE(menuTitles(),
             QStringList({QStringLiteral("Music"), QStringLiteral("Playlist"),
                          QStringLiteral("Tools"), QStringLiteral("Personalization"),
                          QStringLiteral("Help")}));

    auto* queueEmpty = window.findChild<QLabel*>(QStringLiteral("queueEmptyLabel"));
    QVERIFY(queueEmpty != nullptr);
    QCOMPARE(queueEmpty->text(), QStringLiteral("Queue is empty"));

    auto* recsPanel = window.findChild<RecommendationsPanel*>();
    QVERIFY(recsPanel != nullptr);
    bool foundSimilarCard = false;
    for (QToolButton* card :
         recsPanel->findChildren<QToolButton*>(QStringLiteral("recommendationCard"))) {
        if (card->text().contains(QStringLiteral("Similar to favorites")) &&
            card->text().contains(QStringLiteral("Tracks: 0"))) {
            foundSimilarCard = true;
            break;
        }
    }
    QVERIFY(foundSimilarCard);

    auto* libraryPanel = window.findChild<LibraryPanel*>();
    QVERIFY(libraryPanel != nullptr);
    auto* libraryView = libraryPanel->findChild<QTableView*>();
    QVERIFY(libraryView != nullptr);
    QCOMPARE(libraryView->model()->headerData(1, Qt::Horizontal).toString(),
             QStringLiteral("Title"));
    QCOMPARE(libraryView->model()->headerData(2, Qt::Horizontal).toString(),
             QStringLiteral("Artist"));

    auto* playPlaylistBtn =
        window.findChild<QPushButton*>(QStringLiteral("playPlaylistButton"));
    QVERIFY(playPlaylistBtn != nullptr);
    QCOMPARE(playPlaylistBtn->text(), QStringLiteral("Play"));

    ruAction->trigger();
    QCOMPARE(QSettings().value(QStringLiteral("personalization/language")).toString(),
             QStringLiteral("ru"));
    QVERIFY(menuTitles().contains(QStringLiteral("Музыка")));
    QVERIFY(menuTitles().contains(QStringLiteral("Персонализация")));
    QCOMPARE(queueEmpty->text(), QStringLiteral("Очередь пуста"));
}

void GuiTest::themeSwitchAppliesStylesheetAndPersists() {
    QSettings().clear();
    ThemeManager::apply(QStringLiteral("system"));

    MusicLibrary library;
    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);

    auto* systemAction = window.findChild<QAction*>(QStringLiteral("themeSystemAction"));
    auto* darkAction = window.findChild<QAction*>(QStringLiteral("themeDarkAction"));
    auto* lightAction = window.findChild<QAction*>(QStringLiteral("themeLightAction"));
    QVERIFY(systemAction != nullptr);
    QVERIFY(darkAction != nullptr);
    QVERIFY(lightAction != nullptr);
    QVERIFY(systemAction->isChecked());
    QVERIFY(qApp->styleSheet().isEmpty());

    darkAction->trigger();
    const QString darkCss = qApp->styleSheet();
    QVERIFY(!darkCss.isEmpty());
    QVERIFY(qApp->palette().color(QPalette::AlternateBase).lightness() < 60);
    QVERIFY(qApp->palette().color(QPalette::Text).lightness() > 200);
    QCOMPARE(QSettings().value(QStringLiteral("personalization/theme")).toString(),
             QStringLiteral("dark"));

    lightAction->trigger();
    const QString lightCss = qApp->styleSheet();
    QVERIFY(!lightCss.isEmpty());
    QVERIFY(lightCss != darkCss);
    QVERIFY(qApp->palette().color(QPalette::AlternateBase).lightness() > 200);
    QVERIFY(qApp->palette().color(QPalette::Text).lightness() < 60);
    QCOMPARE(QSettings().value(QStringLiteral("personalization/theme")).toString(),
             QStringLiteral("light"));

    systemAction->trigger();
    QVERIFY(qApp->styleSheet().isEmpty());
    QCOMPARE(QSettings().value(QStringLiteral("personalization/theme")).toString(),
             QStringLiteral("system"));

    QSettings().clear();
}

void GuiTest::adaptiveThemePersistsAndRendersVibrantBackdrop() {
    QSettings().clear();
    ThemeManager::apply(QStringLiteral("system"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = writeAudioFile(dir, QStringLiteral("vibrant.mp3"));
    QVERIFY(!file.isEmpty());

    MusicLibrary library;
    Playlist queue;
    Track track = makeTrackFromFile(file);
    track.title = QStringLiteral("Aurora");
    track.artist = QStringLiteral("Artist");
    QImage warmImg(64, 64, QImage::Format_RGB32);
    warmImg.fill(QColor(215, 70, 35));
    {
        QBuffer buffer(&track.coverData);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(warmImg.save(&buffer, "PNG"));
    }
    queue.add(track);
    queue.setCurrentIndex(0);

    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto* darkAction = window.findChild<QAction*>(QStringLiteral("themeDarkAction"));
    auto* lightAction = window.findChild<QAction*>(QStringLiteral("themeLightAction"));
    auto* adaptiveAction = window.findChild<QAction*>(QStringLiteral("themeAdaptiveAction"));
    auto* systemAction = window.findChild<QAction*>(QStringLiteral("themeSystemAction"));
    QVERIFY(darkAction != nullptr);
    QVERIFY(lightAction != nullptr);
    QVERIFY(adaptiveAction != nullptr);
    QVERIFY(systemAction != nullptr);

    darkAction->trigger();
    const QString darkCss = qApp->styleSheet();
    lightAction->trigger();
    const QString lightCss = qApp->styleSheet();

    adaptiveAction->trigger();
    const QString adaptiveCss = qApp->styleSheet();
    QCOMPARE(ThemeManager::currentTheme(), QStringLiteral("adaptive"));
    QCOMPARE(QSettings().value(QStringLiteral("personalization/theme")).toString(),
             QStringLiteral("adaptive"));
    QVERIFY(!adaptiveCss.isEmpty());
    QVERIFY(adaptiveCss != darkCss);
    QVERIFY(adaptiveCss != lightCss);

    const QVector<QColor> fallback = AdaptiveBackdrop::extractColors(QImage(), true);
    QCOMPARE(fallback.size(), 5);
    for (const QColor& c : fallback) {
        QVERIFY(c.isValid());
        QVERIFY(c.saturationF() >= 0.5);
    }

    const QVector<QColor> calm = AdaptiveBackdrop::extractColors(warmImg, false);
    const QVector<QColor> vibrant = AdaptiveBackdrop::extractColors(warmImg, true);
    QCOMPARE(calm.size(), 5);
    QCOMPARE(vibrant.size(), 5);
    QVERIFY(vibrant.first().saturationF() >= calm.first().saturationF());
    QVERIFY(vibrant.first().valueF() >= calm.first().valueF());

    AdaptiveBackdrop backdrop(true, false);
    QVERIFY(!backdrop.isTransitioning());
    backdrop.setImage(warmImg, true);
    QVERIFY(backdrop.isTransitioning());
    for (int i = 0; i < 6; ++i) {
        backdrop.tick(0.1, false, false);
    }
    QVERIFY(!backdrop.isTransitioning());

    QVERIFY(!window.grab().isNull());

    auto* miniModeAction = window.findChild<QAction*>(QStringLiteral("miniModeAction"));
    QVERIFY(miniModeAction != nullptr);
    miniModeAction->trigger();
    QApplication::processEvents();
    MiniPlayerWindow* mini = nullptr;
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (auto* candidate = qobject_cast<MiniPlayerWindow*>(w)) {
            mini = candidate;
            break;
        }
    }
    QVERIFY(mini != nullptr);
    QVERIFY(mini->isVisible());
    QVERIFY(!mini->grab().isNull());

    auto* expandBtn = mini->findChild<QToolButton*>(QStringLiteral("miniExpandButton"));
    QVERIFY(expandBtn != nullptr);
    expandBtn->click();
    QApplication::processEvents();

    systemAction->trigger();
    QVERIFY(qApp->styleSheet().isEmpty());
    QSettings().clear();
}

void GuiTest::customGradientThemeAndDialog() {
    QSettings().clear();
    ThemeManager::apply(QStringLiteral("system"));
    ThemeManager::setCustomGradient(ThemeManager::defaultCustomGradientStart(),
                                    ThemeManager::defaultCustomGradientEnd());

    // Тёмный пользовательский градиент использует тёмную базовую палитру.
    ThemeManager::setCustomGradient(QColor(QStringLiteral("#112233")),
                                    QColor(QStringLiteral("#445566")));
    QCOMPARE(ThemeManager::customGradientStart(), QColor(QStringLiteral("#112233")));
    QCOMPARE(ThemeManager::customGradientEnd(), QColor(QStringLiteral("#445566")));
    ThemeManager::apply(QStringLiteral("custom"));
    QCOMPARE(ThemeManager::currentTheme(), QStringLiteral("custom"));
    QString customCss = qApp->styleSheet();
    QVERIFY(customCss.contains(QStringLiteral("#112233")));
    QVERIFY(customCss.contains(QStringLiteral("#445566")));
    QVERIFY(qApp->palette().color(QPalette::AlternateBase).lightness() < 60);
    QCOMPARE(transportPlayIconColor(qApp->palette()),
             QColor(QStringLiteral("#0f172a")));

    // Светлый градиент переключает базовую палитру на светлую.
    ThemeManager::setCustomGradient(QColor(QStringLiteral("#f0e0d0")),
                                    QColor(QStringLiteral("#d0e0f0")));
    ThemeManager::apply(QStringLiteral("custom"));
    customCss = qApp->styleSheet();
    QVERIFY(customCss.contains(QStringLiteral("#f0e0d0")));
    QVERIFY(customCss.contains(QStringLiteral("#d0e0f0")));
    QVERIFY(qApp->palette().color(QPalette::AlternateBase).lightness() > 200);
    QCOMPARE(transportPlayIconColor(qApp->palette()),
             QColor(QStringLiteral("#ffffff")));

    // Диалог: пресеты, свой вариант и отображение цветов.
    GradientDialog dialog(QColor(QStringLiteral("#112233")),
                          QColor(QStringLiteral("#445566")));
    QCOMPARE(dialog.gradientStart(), QColor(QStringLiteral("#112233")));
    QCOMPARE(dialog.gradientEnd(), QColor(QStringLiteral("#445566")));
    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("gradientPresetCombo"));
    auto* startButton =
        dialog.findChild<QPushButton*>(QStringLiteral("gradientStartButton"));
    auto* endButton = dialog.findChild<QPushButton*>(QStringLiteral("gradientEndButton"));
    QVERIFY(combo != nullptr);
    QVERIFY(startButton != nullptr);
    QVERIFY(endButton != nullptr);
    QCOMPARE(combo->count(), 5);
    QCOMPARE(combo->currentIndex(), 4);
    QCOMPARE(combo->itemText(0), QStringLiteral("Ночь"));
    QCOMPARE(combo->itemText(1), QStringLiteral("Закат"));
    QCOMPARE(combo->itemText(4), QStringLiteral("Свой вариант"));
    QCOMPARE(startButton->text(), QStringLiteral("#112233"));

    combo->setCurrentIndex(1);
    QCOMPARE(dialog.gradientStart(), QColor(QStringLiteral("#22103a")));
    QCOMPARE(dialog.gradientEnd(), QColor(QStringLiteral("#6b2d3c")));

    dialog.setGradientColors(QColor(QStringLiteral("#abcdef")),
                             QColor(QStringLiteral("#123456")));
    QCOMPARE(dialog.gradientStart(), QColor(QStringLiteral("#abcdef")));
    QCOMPARE(dialog.gradientEnd(), QColor(QStringLiteral("#123456")));
    QCOMPARE(combo->currentIndex(), 4);
    QCOMPARE(startButton->text(), QStringLiteral("#ABCDEF"));
    QCOMPARE(endButton->text(), QStringLiteral("#123456"));

    // MainWindow восстанавливает сохранённый пользовательский градиент.
    QSettings settings;
    settings.setValue(QStringLiteral("personalization/theme"), QStringLiteral("custom"));
    settings.setValue(QStringLiteral("personalization/gradientStart"),
                      QStringLiteral("#aa1122"));
    settings.setValue(QStringLiteral("personalization/gradientEnd"),
                      QStringLiteral("#334455"));
    ThemeManager::apply(QStringLiteral("system"));

    MusicLibrary library;
    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);

    auto* customAction = window.findChild<QAction*>(QStringLiteral("themeCustomAction"));
    auto* darkAction = window.findChild<QAction*>(QStringLiteral("themeDarkAction"));
    QVERIFY(customAction != nullptr);
    QVERIFY(darkAction != nullptr);
    QCOMPARE(customAction->text(), QStringLiteral("Свой градиент…"));
    QVERIFY(customAction->isChecked());
    QCOMPARE(ThemeManager::currentTheme(), QStringLiteral("custom"));
    QCOMPARE(ThemeManager::customGradientStart(), QColor(QStringLiteral("#aa1122")));
    QCOMPARE(ThemeManager::customGradientEnd(), QColor(QStringLiteral("#334455")));
    QVERIFY(qApp->styleSheet().contains(QStringLiteral("#aa1122")));
    QVERIFY(qApp->styleSheet().contains(QStringLiteral("#334455")));

    // Отмена диалога возвращает ранее выбранную тему.
    darkAction->trigger();
    QVERIFY(darkAction->isChecked());
    QCOMPARE(ThemeManager::currentTheme(), QStringLiteral("dark"));
    QTimer::singleShot(0, &window, [] {
        if (auto* modal = qobject_cast<GradientDialog*>(QApplication::activeModalWidget())) {
            modal->reject();
        }
    });
    customAction->trigger();
    QVERIFY(darkAction->isChecked());
    QVERIFY(!customAction->isChecked());
    QCOMPARE(ThemeManager::currentTheme(), QStringLiteral("dark"));

    AppTranslator::apply(QStringLiteral("en"));
    QCOMPARE(customAction->text(), QStringLiteral("Custom gradient…"));
    AppTranslator::apply(QStringLiteral("ru"));

    QSettings().clear();
    ThemeManager::apply(QStringLiteral("system"));
    ThemeManager::setCustomGradient(ThemeManager::defaultCustomGradientStart(),
                                    ThemeManager::defaultCustomGradientEnd());
}

void GuiTest::miniModeTogglesAndRestoresMainWindow() {
    QSettings().clear();
    MusicLibrary library;
    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto* miniModeAction = window.findChild<QAction*>(QStringLiteral("miniModeAction"));
    QVERIFY(miniModeAction != nullptr);
    miniModeAction->trigger();
    QApplication::processEvents();

    QVERIFY(!window.isVisible());
    MiniPlayerWindow* mini = nullptr;
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (auto* candidate = qobject_cast<MiniPlayerWindow*>(w)) {
            mini = candidate;
            break;
        }
    }
    QVERIFY(mini != nullptr);
    QVERIFY(mini->isVisible());

    auto* expandBtn = mini->findChild<QToolButton*>(QStringLiteral("miniExpandButton"));
    QVERIFY(expandBtn != nullptr);
    expandBtn->click();
    QApplication::processEvents();

    QVERIFY(window.isVisible());
    QVERIFY(!mini->isVisible());
}

void GuiTest::fullscreenModeAdaptiveBackdropLyricsAndToggle() {
    QSettings().clear();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = writeAudioFile(dir, QStringLiteral("redhot.mp3"));
    QVERIFY(!file.isEmpty());

    LyricsService lyrics(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    lyrics.client().setHttpHandler([](const QUrl&, int, auto done) {
        HttpReply reply;
        reply.status = 200;
        reply.body = QByteArrayLiteral(
            R"({"id":11,"plainLyrics":"First\nSecond\nThird","syncedLyrics":"[00:05.00] First\n[00:12.50] Second\n[00:20.00] Third"})");
        QTimer::singleShot(0, [done = std::move(done), reply]() { done(reply); });
    });

    MusicLibrary library;
    Playlist queue;
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    MainWindow window(engine, library, queue, store, stats, &lyrics, nullptr);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    Track track = makeTrackFromFile(file);
    track.title = QStringLiteral("Red Hot");
    track.artist = QStringLiteral("Motley Crue");
    track.durationMs = 201'000;
    QImage warmImg(64, 64, QImage::Format_RGB32);
    warmImg.fill(QColor(225, 72, 24));
    {
        QBuffer buffer(&track.coverData);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(warmImg.save(&buffer, "PNG"));
    }
    queue.add(track);
    queue.setCurrentIndex(0);

    auto* mainSynced = window.findChild<QListWidget*>(QStringLiteral("syncedLyricsList"));
    QVERIFY(mainSynced != nullptr);
    QTRY_COMPARE(mainSynced->count(), 3);

    auto* fullscreenAction =
        window.findChild<QAction*>(QStringLiteral("fullscreenModeAction"));
    QVERIFY(fullscreenAction != nullptr);
    fullscreenAction->trigger();
    QApplication::processEvents();

    QVERIFY(!window.isVisible());
    FullscreenWindow* fs = nullptr;
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (auto* candidate = qobject_cast<FullscreenWindow*>(w)) {
            fs = candidate;
            break;
        }
    }
    QVERIFY(fs != nullptr);
    QVERIFY(fs->isVisible());
    QVERIFY(fs->isFullScreen());
    QVERIFY(fs->findChild<Visualizer*>() == nullptr);
    QVERIFY(fs->findChild<AlbumCoverWidget*>() == nullptr);

    auto* fsSynced = fs->findChild<QListWidget*>(QStringLiteral("fullscreenSyncedLyricsList"));
    QVERIFY(fsSynced != nullptr);
    QCOMPARE(fsSynced->count(), 3);
    QCOMPARE(fsSynced->item(0)->text(), QStringLiteral("First"));
    QCOMPARE(fsSynced->item(1)->text(), QStringLiteral("Second"));
    QCOMPARE(fsSynced->item(2)->text(), QStringLiteral("Third"));

    fs->setPositionMs(13000);
    QVERIFY(!fsSynced->item(0)->data(Qt::UserRole + 1).toBool());
    QVERIFY(fsSynced->item(1)->data(Qt::UserRole + 1).toBool());
    QVERIFY(!fsSynced->item(2)->data(Qt::UserRole + 1).toBool());

    QSignalSpy seekSpy(&engine, &AudioEngine::seeked);
    emit fsSynced->itemClicked(fsSynced->item(2));
    QCOMPARE(seekSpy.count(), 1);

    auto* lyricsContainer =
        fs->findChild<QWidget*>(QStringLiteral("fullscreenLyricsContainer"));
    auto* lyricsToggle =
        fs->findChild<QToolButton*>(QStringLiteral("fullscreenLyricsToggleButton"));
    QVERIFY(lyricsContainer != nullptr);
    QVERIFY(lyricsToggle != nullptr);
    QVERIFY(lyricsToggle->isChecked());
    QVERIFY(!lyricsContainer->isHidden());

    lyricsToggle->click();
    QApplication::processEvents();
    QVERIFY(!lyricsToggle->isChecked());
    QVERIFY(lyricsContainer->isHidden());
    QCOMPARE(QSettings().value(QStringLiteral("fullscreen/showLyrics")).toBool(), false);

    lyricsToggle->click();
    QApplication::processEvents();
    QVERIFY(lyricsToggle->isChecked());
    QVERIFY(!lyricsContainer->isHidden());
    QCOMPARE(QSettings().value(QStringLiteral("fullscreen/showLyrics")).toBool(), true);

    const QVector<QColor> fallback = FullscreenWindow::extractAdaptiveColors(QImage());
    QCOMPARE(fallback.size(), 5);
    for (const QColor& c : fallback) QVERIFY(c.isValid());

    const QVector<QColor> warmColors = FullscreenWindow::extractAdaptiveColors(warmImg);
    QCOMPARE(warmColors.size(), 5);
    for (const QColor& c : warmColors) QVERIFY(c.isValid());
    QVERIFY(warmColors.first().red() > warmColors.first().blue());

    ThemeManager::apply(QStringLiteral("dark"));
    QVERIFY(!fs->grab().isNull());
    ThemeManager::apply(QStringLiteral("light"));
    QVERIFY(!fs->grab().isNull());
    ThemeManager::apply(QStringLiteral("system"));

    Track longTrack = makeTrackFromFile(file);
    longTrack.title = QStringLiteral("Very Long Track Title That Wraps Across Two Lines Cleanly");
    longTrack.artist = QStringLiteral("SuperLongUnbrokenArtistNameWithoutAnySpacesAtAllToTestWrappingAndElide");
    queue.add(longTrack);
    queue.setCurrentIndex(1);
    QApplication::processEvents();

    auto* fsTitle = fs->findChild<QLabel*>(QStringLiteral("fullscreenTitleLabel"));
    auto* fsArtist = fs->findChild<QLabel*>(QStringLiteral("fullscreenArtistLabel"));
    QVERIFY(fsTitle != nullptr);
    QVERIFY(fsArtist != nullptr);
    QVERIFY(fsTitle->width() >= 240);
    QVERIFY(fsArtist->width() >= 240);
    const QFontMetrics titleFm(fsTitle->font());
    const QFontMetrics artistFm(fsArtist->font());
    QVERIFY(fsTitle->text().contains(QLatin1Char('\n')));
    QVERIFY(fsTitle->height() >= titleFm.height() * 2);
    for (const QString& line : fsTitle->text().split(QLatin1Char('\n'))) {
        QVERIFY(titleFm.horizontalAdvance(line) <= fsTitle->width() + 2);
    }
    QVERIFY(fsArtist->height() >= artistFm.height());
    for (const QString& line : fsArtist->text().split(QLatin1Char('\n'))) {
        QVERIFY(artistFm.horizontalAdvance(line) <= fsArtist->width() + 2);
    }

    QTest::keyClick(fs, Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(window.isVisible());
    QVERIFY(!fs->isVisible());

    auto* libraryPanel = window.findChild<LibraryPanel*>();
    QVERIFY(libraryPanel != nullptr);
    auto* searchEdit = libraryPanel->findChild<QLineEdit*>();
    QVERIFY(searchEdit != nullptr);
    searchEdit->setFocus();
    QApplication::processEvents();
    QTest::keyClick(searchEdit, Qt::Key_F);
    QCOMPARE(searchEdit->text(), QStringLiteral("f"));
    QVERIFY(window.isVisible());
    QVERIFY(!fs->isVisible());

    QSettings().clear();
}

void GuiTest::columnHeadersFitAndMuteControlsSync() {
    QSettings().clear();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString musicDir = dir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/alpha.wav"),
                           "Alpha", "Band A", "LP"));
    QVERIFY(writeTaggedWav(musicDir + QStringLiteral("/beta.wav"),
                           "Beta", "Band B", "LP"));

    Database db(QStringLiteral("gui-columns-mute-test-db"));
    QVERIFY(db.open(dir.filePath(QStringLiteral("library.db"))));
    QVERIFY(db.migrate());
    MusicLibrary library(db);
    library.scan(pathFromDb(musicDir));
    QCOMPARE(static_cast<int>(library.tracks().size()), 2);

    Playlist queue;
    queue.add(library.tracks().front());
    queue.setCurrentIndex(0);
    PlaylistStore store;
    AudioEngine engine;
    ListeningStats stats;

    MainWindow window(engine, library, queue, store, stats);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // Шапки таблиц: «Исполнитель», «Альбом» и «Длительность» не обрезаются.
    auto* libraryPanel = window.findChild<LibraryPanel*>();
    QVERIFY(libraryPanel != nullptr);
    const QList<QString> viewNames = {
        QStringLiteral("libraryTracksView"),
        QStringLiteral("libraryAlbumTracksView"),
    };
    for (const QString& viewName : viewNames) {
        auto* view = libraryPanel->findChild<QTableView*>(viewName);
        QVERIFY2(view != nullptr, qPrintable(viewName));
        QHeaderView* header = view->horizontalHeader();
        for (int column : {2, 3, 4}) {
            const QString title =
                view->model()->headerData(column, Qt::Horizontal).toString();
            const int textWidth = QFontMetrics(header->font()).horizontalAdvance(title);
            QVERIFY2(header->sectionSize(column) >= textWidth + 16,
                     qPrintable(title));
        }
    }

    // Клик по значку громкости в главном окне приглушает и возвращает звук,
    // а пункт меню «Приглушить звук» синхронизирует своё состояние.
    auto* control = window.findChild<ControlPanel*>();
    QVERIFY(control != nullptr);
    auto* volumeIcon = control->findChild<QLabel*>(QStringLiteral("volumeIcon"));
    auto* volumeSlider = control->findChild<QSlider*>(QStringLiteral("volumeSlider"));
    auto* muteAction = window.findChild<QAction*>(QStringLiteral("muteAction"));
    QVERIFY(volumeIcon != nullptr);
    QVERIFY(volumeSlider != nullptr);
    QVERIFY(muteAction != nullptr);

    volumeSlider->setValue(60);
    QApplication::processEvents();
    QCOMPARE(qRound(engine.volume()), 60);
    QVERIFY(!control->isMuted());
    QVERIFY(!muteAction->isChecked());

    QTest::mouseClick(volumeIcon, Qt::LeftButton, Qt::NoModifier,
                      volumeIcon->rect().center());
    QApplication::processEvents();
    QCOMPARE(qRound(engine.volume()), 0);
    QVERIFY(control->isMuted());
    QVERIFY(muteAction->isChecked());

    QTest::mouseClick(volumeIcon, Qt::LeftButton, Qt::NoModifier,
                      volumeIcon->rect().center());
    QApplication::processEvents();
    QCOMPARE(qRound(engine.volume()), 60);
    QVERIFY(!control->isMuted());
    QVERIFY(!muteAction->isChecked());

    muteAction->trigger();
    QApplication::processEvents();
    QCOMPARE(qRound(engine.volume()), 0);
    QVERIFY(control->isMuted());
    QVERIFY(muteAction->isChecked());
    muteAction->trigger();
    QApplication::processEvents();
    QCOMPARE(qRound(engine.volume()), 60);
    QVERIFY(!muteAction->isChecked());

    // Ноль на ползунке тоже включает состояние «приглушено», клик по иконке
    // возвращает последнюю ненулевую громкость.
    volumeSlider->setValue(0);
    QApplication::processEvents();
    QVERIFY(control->isMuted());
    QVERIFY(muteAction->isChecked());
    QTest::mouseClick(volumeIcon, Qt::LeftButton, Qt::NoModifier,
                      volumeIcon->rect().center());
    QApplication::processEvents();
    QCOMPARE(qRound(engine.volume()), 60);
    QVERIFY(!muteAction->isChecked());

    // Полноэкранная кнопка — векторный значок, а не emoji-текст, и тоже
    // переключает приглушение с синхронизацией главного окна.
    auto* fullscreenAction =
        window.findChild<QAction*>(QStringLiteral("fullscreenModeAction"));
    QVERIFY(fullscreenAction != nullptr);
    fullscreenAction->trigger();
    QApplication::processEvents();
    FullscreenWindow* fs = nullptr;
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (auto* candidate = qobject_cast<FullscreenWindow*>(w)) {
            fs = candidate;
            break;
        }
    }
    QVERIFY(fs != nullptr);
    auto* muteBtn =
        fs->findChild<QToolButton*>(QStringLiteral("fullscreenMuteButton"));
    QVERIFY(muteBtn != nullptr);
    QVERIFY(muteBtn->text().isEmpty());
    QVERIFY(!muteBtn->icon().isNull());
    const QImage normalIcon =
        muteBtn->icon().pixmap(QSize(20, 20)).toImage();
    QVERIFY(!normalIcon.isNull());

    muteBtn->click();
    QApplication::processEvents();
    QCOMPARE(qRound(engine.volume()), 0);
    QVERIFY(muteBtn->isChecked());
    QVERIFY(control->isMuted());
    QVERIFY(muteAction->isChecked());
    QVERIFY(muteBtn->icon().pixmap(QSize(20, 20)).toImage() != normalIcon);

    muteBtn->click();
    QApplication::processEvents();
    QCOMPARE(qRound(engine.volume()), 60);
    QVERIFY(!control->isMuted());
    QVERIFY(!muteAction->isChecked());
    QCOMPARE(muteBtn->icon().pixmap(QSize(20, 20)).toImage(), normalIcon);

    QTest::keyClick(fs, Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(window.isVisible());
    QVERIFY(!fs->isVisible());
    QSettings().clear();
}

void GuiTest::shortcutsWorkAndIgnoreSearchInput() {
    QSettings().clear();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file1 = writeAudioFile(dir, QStringLiteral("one.mp3"));
    const QString file2 = writeAudioFile(dir, QStringLiteral("two.mp3"));
    QVERIFY(!file1.isEmpty());
    QVERIFY(!file2.isEmpty());

    MusicLibrary library;
    Playlist queue;
    queue.add(makeTrackFromFile(file1));
    queue.add(makeTrackFromFile(file2));
    queue.setCurrentIndex(0);
    PlaylistStore store;
    AudioEngine engine;
    engine.setVolume(50.0f);
    ListeningStats stats;
    MainWindow window(engine, library, queue, store, stats);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    QWidget* central = window.centralWidget();
    QVERIFY(central != nullptr);
    central->setFocus();
    QApplication::processEvents();

    QTest::keyClick(&window, Qt::Key_Up);
    QCOMPARE(qRound(engine.volume()), 55);

    QTest::keyClick(&window, Qt::Key_Down);
    QCOMPARE(qRound(engine.volume()), 50);

    QTest::keyClick(&window, Qt::Key_N);
    QCOMPARE(queue.currentIndex(), 1);

    auto* libraryPanel = window.findChild<LibraryPanel*>();
    QVERIFY(libraryPanel != nullptr);
    auto* searchEdit = libraryPanel->findChild<QLineEdit*>();
    QVERIFY(searchEdit != nullptr);
    searchEdit->setFocus();
    QApplication::processEvents();

    QTest::keyClick(searchEdit, Qt::Key_N);
    QTest::keyClick(searchEdit, Qt::Key_Space);
    QTest::keyClick(searchEdit, Qt::Key_M);
    QCOMPARE(searchEdit->text(), QStringLiteral("n m"));
    QCOMPARE(queue.currentIndex(), 1);
    QVERIFY(window.isVisible());
}

void GuiTest::playlistPanelShowsAndHydratesAlbumCovers() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString wavPath = dir.filePath(QStringLiteral("covered_track.wav"));
    QVERIFY(writeTaggedWav(wavPath, "Covered Song", "Portishead", "Dummy", 1));

    QByteArray pngBytes;
    {
        QImage img(16, 16, QImage::Format_RGB32);
        img.fill(Qt::red);
        QBuffer buf(&pngBytes);
        QVERIFY(buf.open(QIODevice::WriteOnly));
        QVERIFY(img.save(&buf, "PNG"));
    }
    {
#ifdef _WIN32
        TagLib::RIFF::WAV::File wav(wavPath.toStdWString().c_str());
#else
        TagLib::RIFF::WAV::File wav(wavPath.toUtf8().constData());
#endif
        QVERIFY(wav.isValid());
        auto* id3 = wav.ID3v2Tag();
        QVERIFY(id3 != nullptr);
        auto* pic = new TagLib::ID3v2::AttachedPictureFrame;
        pic->setMimeType("image/png");
        pic->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
        pic->setPicture(TagLib::ByteVector(pngBytes.constData(), pngBytes.size()));
        id3->addFrame(pic);
        QVERIFY(wav.save());
    }

    PlaylistStore store;
    QVERIFY(store.create(QStringLiteral("Heart")));
    PlaylistsPanel panel(store);
    QListWidget* playlists = childList(panel, "playlistsList");
    QListWidget* tracks = childList(panel, "playlistTracksList");
    QVERIFY(playlists != nullptr);
    QVERIFY(tracks != nullptr);
    playlists->setCurrentRow(0);

    panel.addFiles({wavPath});
    const PlaylistStore::Entry* entry = store.find(QStringLiteral("Heart"));
    QVERIFY(entry != nullptr);
    QCOMPARE(entry->playlist->size(), 1);
    QVERIFY(!entry->playlist->at(0).coverData.isEmpty());
    QCOMPARE(entry->playlist->at(0).artist, QStringLiteral("Portishead"));
    QVERIFY(!playlists->item(0)->icon().isNull());
    QVERIFY(!tracks->item(0)->icon().isNull());

    // Старый .plst без coverData и artist подтягивает теги/обложку при загрузке.
    const QString plstPath = dir.filePath(QStringLiteral("legacy.plst"));
    QFile legacyFile(plstPath);
    QVERIFY(legacyFile.open(QIODevice::WriteOnly));
    const QByteArray legacyJson =
        QByteArrayLiteral("{\"playlists\":[{\"name\":\"Heart\",\"kind\":\"user\",\"tracks\":[{\"path\":\"") +
        wavPath.toUtf8() +
        QByteArrayLiteral("\",\"title\":\"covered_track\",\"artist\":\"\",\"album\":\"\",\"trackNumber\":0,\"durationMs\":0,\"coverData\":\"\"}]}]}");
    QCOMPARE(legacyFile.write(legacyJson), legacyJson.size());
    legacyFile.close();

    PlaylistStore hydrated;
    QVERIFY(hydrated.load(std::filesystem::u8path(plstPath.toStdString())));
    const PlaylistStore::Entry* loaded = hydrated.find(QStringLiteral("Heart"));
    QVERIFY(loaded != nullptr);
    QCOMPARE(loaded->playlist->size(), 1);
    QCOMPARE(loaded->playlist->at(0).title, QStringLiteral("Covered Song"));
    QCOMPARE(loaded->playlist->at(0).artist, QStringLiteral("Portishead"));
    QVERIFY(!loaded->playlist->at(0).coverData.isEmpty());
}

int main(int argc, char** argv) {
    // QtTest writes to stdout via stdio; on Windows a piped stdout is fully
    // buffered, so an early crash would lose all test diagnostics.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    // On Windows QtTest sends its plain-text log to OutputDebugString unless
    // stderr logging is forced, so ctest would capture no test results at all.
    qputenv("QT_FORCE_STDERR_LOGGING", "1");
    QApplication app(argc, argv);
    GuiTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_gui.moc"
