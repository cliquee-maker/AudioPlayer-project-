#pragma once

#include "library/Track.hpp"

#include <QAbstractTableModel>
#include <QHash>
#include <QIcon>

#include <vector>

class MusicLibrary;

class LibraryModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Role { TrackNumberRole = Qt::UserRole + 1 };

    explicit LibraryModel(QObject* parent = nullptr);
    explicit LibraryModel(MusicLibrary& library, QObject* parent = nullptr);

    void setTracks(std::vector<Track> tracks);
    void refreshHeaders();

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

private:
    const std::vector<Track>& tracks() const;
    QIcon iconFor(const Track& track) const;

    MusicLibrary* library_ = nullptr;
    std::vector<Track> ownedTracks_;
    mutable QHash<QString, QIcon> iconCache_;
};
