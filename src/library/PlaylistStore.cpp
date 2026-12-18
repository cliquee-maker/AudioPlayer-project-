#include "library/PlaylistStore.hpp"

#include "library/MusicLibrary.hpp"
#include "library/Playlist.hpp"

#include <nlohmann/json.hpp>

#include <QByteArray>
#include <QFile>
#include <QSaveFile>
#include <QString>

#include <exception>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using json = nlohmann::json;

// Имя папки и id полки RecommendationEngine. Совпадение по id, а не по
// заголовку: заголовок полки может меняться, имя папки — это данные store.
struct RecommendedFolder {
    QString id;
    QString name;
};

const QList<RecommendedFolder>& recommendedFolders() {
    static const QList<RecommendedFolder> folders = {
        {QStringLiteral("similar"), QStringLiteral("Похожее на любимое")},
        {QStringLiteral("genres"), QStringLiteral("Любимые жанры")},
        {QStringLiteral("evening"), QStringLiteral("Для вечера")},
        {QStringLiteral("new"), QStringLiteral("Новое из библиотеки")},
    };
    return folders;
}

bool sameTracks(const Playlist& playlist, const std::vector<Track>& tracks) {
    if (playlist.size() != static_cast<int>(tracks.size())) return false;
    for (int i = 0; i < playlist.size(); ++i) {
        if (playlist.at(i).path != tracks[static_cast<std::size_t>(i)].path) return false;
    }
    return true;
}

json trackToJson(const Track& track) {
    json item;
    item["path"] = track.path.u8string();
    item["title"] = track.title.toStdString();
    item["artist"] = track.artist.toStdString();
    item["album"] = track.album.toStdString();
    item["trackNumber"] = track.trackNumber;
    item["genre"] = track.genre.toStdString();
    item["durationMs"] = track.durationMs;
    item["coverData"] = track.coverData.toBase64().toStdString();
    return item;
}

QString jsonString(const json& item, const char* key) {
    return QString::fromStdString(item.at(key).get<std::string>());
}

}  // namespace

PlaylistStore::PlaylistStore(QObject* parent) : QObject(parent) {}

const std::vector<PlaylistStore::Entry>& PlaylistStore::playlists() const {
    return playlists_;
}

const PlaylistStore::Entry* PlaylistStore::find(const QString& name) const {
    const QString trimmed = name.trimmed();
    for (const Entry& entry : playlists_) {
        if (entry.name.compare(trimmed, Qt::CaseInsensitive) == 0) return &entry;
    }
    return nullptr;
}

bool PlaylistStore::create(const QString& name, Kind kind) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || find(trimmed) != nullptr) return false;

    auto* playlist = new Playlist(this);
    connect(playlist, &Playlist::changed, this, &PlaylistStore::changed);
    playlists_.push_back({trimmed, kind, playlist});
    emit changed();
    return true;
}

bool PlaylistStore::addTrack(const QString& name, const Track& track) {
    const Entry* entry = find(name);
    if (entry == nullptr) return false;
    // Playlist::add эмитит changed -> наружу уходит через соединение из create().
    entry->playlist->add(track);
    return true;
}

bool PlaylistStore::removeTrack(const QString& name, int index) {
    const Entry* entry = find(name);
    if (entry == nullptr || entry->kind != Kind::User) return false;
    if (index < 0 || index >= entry->playlist->size()) return false;
    entry->playlist->removeAt(index);
    return true;
}

bool PlaylistStore::removePlaylist(const QString& name) {
    const QString trimmed = name.trimmed();
    for (auto it = playlists_.begin(); it != playlists_.end(); ++it) {
        if (it->name.compare(trimmed, Qt::CaseInsensitive) != 0) continue;
        if (it->kind != Kind::User) return false;
        Playlist* playlist = it->playlist;
        playlists_.erase(it);
        delete playlist;
        emit changed();
        return true;
    }
    return false;
}

void PlaylistStore::ensureRecommended() {
    // Создаются пустыми: applyRecommendations() наполняет их после пересборки.
    for (const RecommendedFolder& folder : recommendedFolders()) {
        create(folder.name, Kind::Recommendation);
    }
}

void PlaylistStore::applyRecommendations(const QList<RecommendationShelf>& shelves) {
    for (const RecommendedFolder& folder : recommendedFolders()) {
        const Entry* entry = find(folder.name);
        if (entry == nullptr || entry->kind != Kind::Recommendation) continue;

        std::vector<Track> tracks;
        for (const RecommendationShelf& shelf : shelves) {
            if (shelf.id != folder.id) continue;
            tracks.reserve(static_cast<std::size_t>(shelf.items.size()));
            for (const RecommendationItem& item : shelf.items) tracks.push_back(item.track);
            break;
        }
        // Без проверки каждая пересборка перезаписывает .plst (с обложками)
        // и перестраивает панель, хотя содержимое папки не изменилось.
        if (sameTracks(*entry->playlist, tracks)) continue;
        entry->playlist->replaceTracks(tracks);
    }
}

bool PlaylistStore::save(const std::filesystem::path& file) const {
    json document;
    document["playlists"] = json::array();
    for (const Entry& entry : playlists_) {
        json item;
        item["name"] = entry.name.toStdString();
        item["kind"] = entry.kind == Kind::User ? "user" : "recommendation";
        item["tracks"] = json::array();
        for (int i = 0; i < entry.playlist->size(); ++i) {
            item["tracks"].push_back(trackToJson(entry.playlist->at(i)));
        }
        document["playlists"].push_back(std::move(item));
    }

    QSaveFile output(QString::fromStdString(file.u8string()));
    if (!output.open(QIODevice::WriteOnly)) return false;
    const QByteArray data = QByteArray::fromStdString(document.dump(2));
    if (output.write(data) != data.size()) return false;
    return output.commit();
}

bool PlaylistStore::load(const std::filesystem::path& file) {
    QFile input(QString::fromStdString(file.u8string()));
    if (!input.open(QIODevice::ReadOnly)) return false;
    const QByteArray data = input.readAll();

    // Сначала полностью проверяем документ; store меняем только после этого.
    struct LoadedEntry {
        QString name;
        Kind kind = Kind::User;
        std::vector<Track> tracks;
    };
    std::vector<LoadedEntry> loaded;

    try {
        const json document = json::parse(data.toStdString());
        const json& list = document.at("playlists");
        if (!list.is_array()) return false;
        for (const json& item : list) {
            if (!item.is_object()) return false;

            LoadedEntry entry;
            entry.name = jsonString(item, "name").trimmed();
            if (entry.name.isEmpty()) return false;

            const QString kind = jsonString(item, "kind");
            if (kind == QStringLiteral("user")) {
                entry.kind = Kind::User;
            } else if (kind == QStringLiteral("recommendation")) {
                entry.kind = Kind::Recommendation;
            } else {
                return false;
            }

            for (const LoadedEntry& existing : loaded) {
                if (existing.name.compare(entry.name, Qt::CaseInsensitive) == 0) {
                    return false;
                }
            }

            const json& tracks = item.at("tracks");
            if (!tracks.is_array()) return false;
            for (const json& trackItem : tracks) {
                if (!trackItem.is_object()) return false;
                Track track;
                track.path = std::filesystem::u8path(
                    trackItem.at("path").get<std::string>());
                track.title = trackItem.contains("title") ? jsonString(trackItem, "title")
                                                          : QString();
                track.artist = trackItem.contains("artist")
                                   ? jsonString(trackItem, "artist")
                                   : QString();
                track.album = trackItem.contains("album") ? jsonString(trackItem, "album")
                                                          : QString();
                track.trackNumber = trackItem.value("trackNumber", 0);
                track.genre = trackItem.contains("genre") ? jsonString(trackItem, "genre")
                                                          : QString();
                track.durationMs = trackItem.value("durationMs", qint64{0});
                if (trackItem.contains("coverData")) {
                    track.coverData = QByteArray::fromBase64(QByteArray::fromStdString(
                        trackItem.at("coverData").get<std::string>()));
                }
                if (track.coverData.isEmpty() ||
                    (track.artist.isEmpty() && track.album.isEmpty() &&
                     track.durationMs <= 0)) {
                    std::error_code ec;
                    if (std::filesystem::is_regular_file(track.path, ec)) {
                        const Track fresh = MusicLibrary::readTrackMetadata(track.path);
                        const QString stem =
                            QString::fromStdString(track.path.stem().u8string());
                        if ((track.title.isEmpty() || track.title == stem) &&
                            !fresh.title.isEmpty()) {
                            track.title = fresh.title;
                        }
                        if (track.artist.isEmpty()) track.artist = fresh.artist;
                        if (track.album.isEmpty()) track.album = fresh.album;
                        if (track.genre.isEmpty()) track.genre = fresh.genre;
                        if (track.trackNumber == 0) track.trackNumber = fresh.trackNumber;
                        if (track.durationMs <= 0) track.durationMs = fresh.durationMs;
                        if (track.coverData.isEmpty()) track.coverData = fresh.coverData;
                    }
                }
                entry.tracks.push_back(std::move(track));
            }
            loaded.push_back(std::move(entry));
        }
    } catch (const std::exception&) {
        return false;
    }

    for (Entry& entry : playlists_) delete entry.playlist;
    playlists_.clear();
    if (loaded.empty()) emit changed();

    for (const LoadedEntry& entry : loaded) {
        create(entry.name, entry.kind);
        const Entry* created = find(entry.name);
        for (const Track& track : entry.tracks) created->playlist->add(track);
    }
    return true;
}
