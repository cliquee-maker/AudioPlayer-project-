#include "audio/AudioEngine.hpp"
#include "gui/ControlPanel.hpp"
#include "gui/LibraryPanel.hpp"
#include "gui/MainWindow.hpp"
#include "gui/PlaylistsPanel.hpp"
#include "gui/QueuePanel.hpp"
#include "gui/RecommendationsPanel.hpp"
#include "library/MusicLibrary.hpp"
#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"
#include "stats/ListeningStats.hpp"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QtTest>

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

}  // namespace

class GuiTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void queueShowsAndEditsPlaylist();
    void autoAdvanceStopsAtEnd();
    void singleTrackDoesNotWrap();
    void playlistsPanelPlaysSelected();
    void recommendationCardsShowRealCounts();
    void libraryContextMenuActions();
    void playlistPanelAddsFilesAndQueuesTrack();
    void mainWindowDoesNotRestoreLibraryAsQueue();
    void playingPlaylistReplacesPreviousQueue();
    void activatingCatalogTrackBuildsAndShufflesQueue();
    void shufflePrevReturnsPreviouslyPlayedTracks();
    void shuffleNextFollowsVisibleQueueOrder();
    void shuffleAutoAdvanceStopsAtEnd();
};

// Библиотека и MainWindow читают QSettings: в тестовом режиме они не должны
// касаться реальной папки пользователя.
void GuiTest::initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("AudioPlayerTests"));
    QCoreApplication::setApplicationName(QStringLiteral("GuiTests"));
    QSettings().clear();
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

    QVERIFY(store.addTrack(QStringLiteral("Для вечера"), makeTrack(QStringLiteral("x"))));

    const auto updated =
        panel.findChildren<QToolButton*>(QStringLiteral("recommendationCard"));
    QCOMPARE(updated.size(), 4);
    int withOneTrack = 0;
    for (QToolButton* card : updated) {
        if (card->text().contains(QStringLiteral("Треков: 1"))) {
            ++withOneTrack;
            QVERIFY(card->text().contains(QStringLiteral("Для вечера")));
        } else {
            QVERIFY(card->text().contains(QStringLiteral("Треков: 0")));
        }
    }
    QCOMPARE(withOneTrack, 1);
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
        return std::filesystem::u8path(dir.filePath(QString::fromLatin1(name)).toStdString());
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

QTEST_MAIN(GuiTest)
#include "test_gui.moc"
