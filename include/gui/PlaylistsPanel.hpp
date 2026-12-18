#pragma once

#include <QStringList>
#include <QWidget>

#include <functional>

class PlaylistStore;
class QEvent;
class QListWidget;
class QPushButton;

// Страница «Мои плейлисты»: список пользовательских плейлистов, их треки
// и запуск выбранного списка в активную очередь.
class PlaylistsPanel : public QWidget {
    Q_OBJECT
public:
    explicit PlaylistsPanel(PlaylistStore& store, QWidget* parent = nullptr);

public slots:
    void createPlaylist();
    void deletePlaylist();
    void addTracks();
    void addFiles(const QStringList& files);
    void deleteTrack();

signals:
    void backRequested();
    void playRequested(const QString& name);
    void trackQueueRequested(const QString& name, int trackIndex);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refresh();
    void refreshTracks();
    void updateButtons();
    QString selectedName() const;

    PlaylistStore& store_;
    QListWidget* playlists_;
    QListWidget* tracks_;
    QPushButton* addTracksButton_;
    QPushButton* playButton_;
    QPushButton* deletePlaylistButton_;
    QPushButton* deleteTrackButton_;
    std::function<void()> retranslateUi_;
};
