#pragma once

#include "library/Track.hpp"

#include <QList>
#include <QWidget>

#include <vector>

class LibraryModel;
class MusicLibrary;
class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QListWidget;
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

protected:
    void changeEvent(QEvent* event) override;

private:
    void rebuildAlbums();
    void filterAlbums(const QString& text);
    void applyViewMode(int index);

    MusicLibrary& library_;
    LibraryModel* model_;
    QSortFilterProxyModel* proxy_;
    QTableView* view_;
    QListWidget* albumsView_;
    QStackedWidget* viewStack_;
    QComboBox* viewModeCombo_;
    QLabel* folderLabel_;
    QLineEdit* search_;
    bool hasCustomFolder_ = false;
};
