#pragma once

// ============================================================================
// Именованные плейлисты: пользовательские и рекомендательные папки.
// Хранит готовые Playlist — второго контейнера треков нет. Весь store
// (оба Kind) сохраняется в один .plst (JSON) и загружается обратно;
// активная очередь в файл не входит.
// ============================================================================

#include "library/Track.hpp"
#include "recommend/RecommendationTypes.hpp"

#include <QObject>
#include <QString>

#include <filesystem>
#include <vector>

class Playlist;

class PlaylistStore : public QObject {
    Q_OBJECT
public:
    enum class Kind { User, Recommendation };

    struct Entry {
        QString name;
        Kind kind = Kind::User;
        Playlist* playlist = nullptr;
    };

    explicit PlaylistStore(QObject* parent = nullptr);

    // Указатели Entry/Playlist живут до удаления store; Entry-указатель
    // нельзя кэшировать между вызовами create() — vector перераспределяется.
    const std::vector<Entry>& playlists() const;
    const Entry* find(const QString& name) const;

    bool create(const QString& name, Kind kind = Kind::User);
    bool addTrack(const QString& name, const Track& track);
    bool removeTrack(const QString& name, int index);
    bool removePlaylist(const QString& name);
    void ensureRecommended();

    // Наполняет рекомендательные папки полками движка по id полки. Папка,
    // которой нет среди полок, очищается; пользовательские не затрагиваются.
    void applyRecommendations(const QList<RecommendationShelf>& shelves);

    bool save(const std::filesystem::path& file) const;  // все плейлисты, JSON .plst
    bool load(const std::filesystem::path& file);        // заменяет store при успехе

signals:
    void changed();  // состав/порядок любого плейлиста изменился

private:
    std::vector<Entry> playlists_;
};
