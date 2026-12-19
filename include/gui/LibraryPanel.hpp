#pragma once

#include "library/Track.hpp"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QWidget>

#include <vector>

class LibraryModel;
class MusicLibrary;
class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSortFilterProxyModel;
class QStackedWidget;
class QTableView;

class LibraryPanel : public QWidget {
    Q_OBJECT
public:
    explicit LibraryPanel(MusicLibrary& library, QWidget* parent = nullptr);

    // Выбранный и следующие треки в порядке proxy (сортировка/фильтр каталога).
    std::vector<Track> tracksFrom(int sourceRow) const;

public slots:
    void chooseFolder();

signals:
    void trackActivated(int sourceRow);         // двойной клик/Enter по треку
    void trackQueued(int sourceRow);            // «Добавить в очередь»
    void trackPlaylistRequested(int sourceRow); // «Добавить в плейлист…»
    void albumActivated(const QList<int>& sourceRows);
    void albumQueued(const QList<int>& sourceRows);
    void albumPlaylistRequested(const QList<int>& sourceRows);
    void statisticsRequested();

protected:
    void changeEvent(QEvent* event) override;

private:
    struct AlbumEntry {
        QString key;
        QString title;
        QString artist;
        QList<int> rows;
        QByteArray coverData;
        bool isUnknown = false;
    };

    void rebuildAlbums();
    void filterAlbums(const QString& text);
    void applyViewMode(int index);
    void openAlbum(const QString& key);
    void closeAlbum();
    void refreshOpenedAlbum();
    void updateTopControlWidths();
    void updateColumnWidths();

    MusicLibrary& library_;
    LibraryModel* model_;
    QSortFilterProxyModel* proxy_;
    QTableView* view_;
    QListWidget* albumsView_;
    QWidget* albumPage_ = nullptr;
    QLabel* albumCoverLabel_ = nullptr;
    QLabel* albumTitleLabel_ = nullptr;
    QLabel* albumMetaLabel_ = nullptr;
    QPushButton* albumPlayButton_ = nullptr;
    QPushButton* albumBackButton_ = nullptr;
    LibraryModel* albumTracksModel_ = nullptr;
    QTableView* albumTracksView_ = nullptr;
    QStackedWidget* viewStack_;
    QComboBox* viewModeCombo_;
    QPushButton* statsButton_ = nullptr;
    QLabel* folderLabel_;
    QLineEdit* search_;
    std::vector<AlbumEntry> albums_;
    QString openedAlbumKey_;
    QList<int> openedAlbumRows_;
    bool hasCustomFolder_ = false;
};
