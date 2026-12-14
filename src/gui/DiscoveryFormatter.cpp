#include "gui/DiscoveryFormatter.hpp"

#include <QCoreApplication>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace {

QString trText(const char* text) {
    return QCoreApplication::translate("MainWindow", text);
}

QString translateError(const QString& error) {
    const QString translated =
        QCoreApplication::translate("App", error.toUtf8().constData());
    return translated.isEmpty() ? error : translated;
}

}  // namespace

QString formatApiRecommendations(const ArtistDiscoveryResult& result,
                                 const std::vector<Track>& libraryTracks) {
    if (!result.seedError.isEmpty()) {
        return trText("Ошибка MusicBrainz для «%1»: %2")
            .arg(result.queryArtist, translateError(result.seedError));
    }
    if (!result.seedFound) {
        if (result.loading) {
            return trText("Загрузка данных MusicBrainz для «%1»…")
                .arg(result.queryArtist);
        }
        return trText("Исполнитель «%1» не найден в MusicBrainz.")
            .arg(result.queryArtist);
    }

    QSet<QString> ownedArtists;
    QSet<QString> ownedAlbums;
    for (const Track& track : libraryTracks) {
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
    lines << trText("Исполнитель (MusicBrainz): %1").arg(heading);
    if (!result.genres.isEmpty()) {
        lines << trText("Жанры: %1")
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
        lines << trText("Не удалось получить список релизов: %1")
                     .arg(translateError(result.releasesError));
    } else if (result.loading && result.releaseGroups.isEmpty()) {
        lines << trText("Загрузка релизов…");
    } else if (missing.isEmpty()) {
        lines << trText("Все найденные релизы уже есть в вашей библиотеке.");
    } else {
        lines << trText("Релизы, которых нет в библиотеке:");
        const int count = std::min(10, static_cast<int>(missing.size()));
        for (int i = 0; i < count; ++i) {
            const MbReleaseGroup& g = missing.at(i);
            const QString date = g.firstReleaseDate.isEmpty()
                ? trText("дата неизвестна")
                : g.firstReleaseDate;
            const QString type = g.primaryType.isEmpty()
                ? QString()
                : QStringLiteral(" [%1]").arg(g.primaryType);
            lines << QStringLiteral("• %1 (%2)%3").arg(g.title, date, type);
        }
    }

    if (result.listenBrainzEnabled) {
        lines << QString();
        lines << trText("Похожие исполнители (ListenBrainz):");
        if (result.similarLoading && result.similarArtists.isEmpty()) {
            lines << trText("Загрузка похожих исполнителей из ListenBrainz…");
        } else if (!result.similarError.isEmpty()) {
            lines << trText("Не удалось получить похожих исполнителей: %1")
                         .arg(translateError(result.similarError));
        } else if (result.similarArtists.isEmpty()) {
            lines << trText("Похожие исполнители не найдены.");
        } else {
            for (const SimilarArtistDetails& sim : result.similarArtists) {
                QString artistLine = QStringLiteral("• %1").arg(sim.name);
                if (ownedArtists.contains(sim.name.trimmed().toLower())) {
                    artistLine += trText(" [в библиотеке]");
                }
                lines << artistLine;

                if (!sim.detailsLoaded) {
                    lines << trText("  Загрузка альбомов и треков…");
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
                        lines << trText("  Альбомы: %1")
                                     .arg(albumLabels.join(QStringLiteral(", ")));
                    }
                    if (!sim.tracks.isEmpty()) {
                        QStringList trackLabels;
                        for (const LbTopRecording& track : sim.tracks) {
                            trackLabels << track.title;
                        }
                        lines << trText("  Треки: %1")
                                     .arg(trackLabels.join(QStringLiteral(", ")));
                    }
                }
            }
        }
    }

    lines << QString();
    lines << trText("Сайд-проекты (MusicBrainz):");
    for (const ArtistSideProject& side : result.sideProjects) {
        QString attribution;
        if (!side.viaMember.isEmpty()) {
            attribution = trText(" — сайд-проект (%1)").arg(side.viaMember);
        } else if (side.relation == QStringLiteral("subgroup")) {
            attribution = trText(" — подгруппа");
        } else if (side.relation == QStringLiteral("collaboration")) {
            attribution = trText(" — коллаборация");
        } else if (side.relation == QStringLiteral("member")) {
            attribution = trText(" — участник");
        }
        QString sideLine = QStringLiteral("• %1%2").arg(side.name, attribution);
        if (ownedArtists.contains(side.name.trimmed().toLower())) {
            sideLine += trText(" [в библиотеке]");
        }
        lines << sideLine;
    }
    if (result.sideProjectsLoading) {
        lines << trText("Поиск сайд-проектов в MusicBrainz…");
    } else if (result.sideProjects.isEmpty()) {
        lines << trText("Сайд-проекты не найдены.");
    }

    return lines.join(QLatin1Char('\n'));
}
