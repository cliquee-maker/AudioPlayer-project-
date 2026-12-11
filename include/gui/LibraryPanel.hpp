#pragma once

#include "library/Track.hpp"

#include <QWidget>

#include <vector>

class LibraryModel;
class MusicLibrary;
class QEvent;
class QLabel;
class QLineEdit;
class QSortFilterProxyModel;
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

protected:
    void changeEvent(QEvent* event) override;

private:
    MusicLibrary& library_;
    LibraryModel* model_;
    QSortFilterProxyModel* proxy_;
    QTableView* view_;
    QLabel* folderLabel_;
    QLineEdit* search_;
    bool hasCustomFolder_ = false;
};
