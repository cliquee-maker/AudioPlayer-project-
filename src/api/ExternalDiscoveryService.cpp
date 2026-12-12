#include "api/ExternalDiscoveryService.hpp"

#include <QSet>

#include <algorithm>

namespace {

constexpr int kMaxMemberLookups = 3;
constexpr int kMaxSideProjects = 10;
constexpr int kMaxSimilarArtists = 4;
constexpr int kMaxAlbumsPerArtist = 4;
constexpr int kMaxTracksPerArtist = 5;

bool sameIdentifier(const QString& a, const QString& b) {
    const QString cleanA = a.trimmed();
    const QString cleanB = b.trimmed();
    return !cleanA.isEmpty() &&
           cleanA.compare(cleanB, Qt::CaseInsensitive) == 0;
}

bool isSideProjectRelation(const MbArtistRelation& rel) {
    if ((rel.type == QStringLiteral("member of band") ||
         rel.type == QStringLiteral("founder")) &&
        rel.direction == QStringLiteral("forward")) {
        return true;
    }
    return rel.type == QStringLiteral("collaboration") ||
           rel.type == QStringLiteral("subgroup") ||
           rel.type == QStringLiteral("is person");
}

QString directRelationKind(const MbArtistRelation& rel) {
    if (rel.type == QStringLiteral("subgroup")) return QStringLiteral("subgroup");
    if (rel.type == QStringLiteral("collaboration")) {
        return QStringLiteral("collaboration");
    }
    if (rel.type == QStringLiteral("is person")) {
        return QStringLiteral("side_project");
    }
    if ((rel.type == QStringLiteral("member of band") ||
         rel.type == QStringLiteral("founder")) &&
        rel.direction == QStringLiteral("forward")) {
        return QStringLiteral("member");
    }
    return {};
}

void mergeSideProject(QList<ArtistSideProject>& list, const QString& mbid,
                      const QString& name, const QString& relation,
                      const QString& viaMember) {
    const QString cleanName = name.trimmed();
    if (cleanName.isEmpty()) return;

    for (ArtistSideProject& existing : list) {
        const bool sameMbid = !mbid.trimmed().isEmpty() &&
                              sameIdentifier(existing.mbid, mbid);
        const bool sameName = sameIdentifier(existing.name, cleanName);
        if (!sameMbid && !sameName) continue;

        if (!viaMember.isEmpty()) {
            const QStringList parts =
                existing.viaMember.split(QStringLiteral(", "), Qt::SkipEmptyParts);
            bool alreadyListed = false;
            for (const QString& part : parts) {
                if (sameIdentifier(part, viaMember)) {
                    alreadyListed = true;
                    break;
                }
            }
            if (!alreadyListed) {
                existing.viaMember = existing.viaMember.isEmpty()
                    ? viaMember
                    : existing.viaMember + QStringLiteral(", ") + viaMember;
            }
        }
        return;
    }

    if (list.size() >= kMaxSideProjects) return;

    ArtistSideProject project;
    project.mbid = mbid.trimmed();
    project.name = cleanName;
    project.relation = relation;
    project.viaMember = viaMember.trimmed();
    list.append(project);
}

QList<MbArtistRelation> extractBandMembers(
    const QList<MbArtistRelation>& relations) {
    QList<MbArtistRelation> active;
    QList<MbArtistRelation> past;
    QSet<QString> seenMbids;

    for (const MbArtistRelation& rel : relations) {
        if ((rel.type != QStringLiteral("member of band") &&
             rel.type != QStringLiteral("founder")) ||
            rel.direction != QStringLiteral("backward")) {
            continue;
        }
        const QString mbidKey = rel.mbid.trimmed().toLower();
        if (mbidKey.isEmpty() || seenMbids.contains(mbidKey)) continue;
        seenMbids.insert(mbidKey);
        if (rel.ended) {
            past.append(rel);
        } else {
            active.append(rel);
        }
    }

    QList<MbArtistRelation> members = active;
    members.append(past);
    if (members.size() > kMaxMemberLookups) {
        members = members.mid(0, kMaxMemberLookups);
    }
    return members;
}

bool isListenBrainzNotFound(const QString& error) {
    return error == QStringLiteral("Данные ListenBrainz не найдены");
}

}  // namespace

QStringList ArtistDiscoveryResult::allRelatedArtistNames() const {
    QStringList names;
    QSet<QString> seen;

    auto appendUnique = [&names, &seen](const QString& name) {
        const QString trimmed = name.trimmed();
        const QString key = trimmed.toLower();
        if (trimmed.isEmpty() || seen.contains(key)) return;
        seen.insert(key);
        names.append(trimmed);
    };

    for (const SimilarArtistDetails& sim : similarArtists) {
        appendUnique(sim.name);
    }
    for (const ArtistSideProject& side : sideProjects) {
        appendUnique(side.name);
    }
    return names;
}

ExternalDiscoveryService::ExternalDiscoveryService(
    MusicBrainzClient* musicBrainz, ListenBrainzClient* listenBrainz,
    QObject* parent)
    : QObject(parent),
      musicBrainz_(musicBrainz),
      listenBrainz_(listenBrainz) {}

const ArtistDiscoveryResult& ExternalDiscoveryService::result() const {
    return result_;
}

void ExternalDiscoveryService::cancel() {
    ++generation_;
    if (musicBrainz_ != nullptr) musicBrainz_->cancel();
    if (listenBrainz_ != nullptr) listenBrainz_->cancel();
    result_.loading = false;
    result_.sideProjectsLoading = false;
    result_.similarLoading = false;
    mbDone_ = true;
    lbDone_ = true;
}

void ExternalDiscoveryService::finishIfDone() {
    result_.loading = !(mbDone_ && lbDone_);
}

void ExternalDiscoveryService::fetch(const QString& artistName) {
    const QString trimmed = artistName.trimmed();
    cancel();

    const quint64 gen = ++generation_;
    result_ = ArtistDiscoveryResult{};
    result_.queryArtist = trimmed;
    result_.listenBrainzEnabled = (listenBrainz_ != nullptr);

    if (musicBrainz_ == nullptr || trimmed.isEmpty()) {
        result_.seedError = trimmed.isEmpty()
            ? QStringLiteral("Пустое имя артиста")
            : QStringLiteral("MusicBrainz клиент не задан");
        emit updated(result_);
        return;
    }

    result_.loading = true;
    mbDone_ = false;
    lbDone_ = (listenBrainz_ == nullptr);
    emit updated(result_);

    musicBrainz_->searchArtist(
        trimmed,
        [this, gen](const QList<MbArtistMatch>& matches, const QString& error) {
            if (gen != generation_) return;
            if (!error.isEmpty()) {
                result_.seedError = error;
                result_.loading = false;
                mbDone_ = true;
                lbDone_ = true;
                emit updated(result_);
                return;
            }
            if (matches.isEmpty()) {
                result_.seedFound = false;
                result_.loading = false;
                mbDone_ = true;
                lbDone_ = true;
                emit updated(result_);
                return;
            }

            result_.seedFound = true;
            result_.seedArtist = matches.first();
            emit updated(result_);

            const QString seedMbid = result_.seedArtist.mbid;
            fetchMusicBrainzChain(gen, seedMbid);
            if (listenBrainz_ != nullptr) {
                fetchListenBrainzChain(gen, seedMbid);
            }
        });
}

void ExternalDiscoveryService::fetchMusicBrainzChain(quint64 gen,
                                                     const QString& seedMbid) {
    musicBrainz_->artistInfo(seedMbid, [this, gen, seedMbid](
                                           const MbArtistInfo& info) {
        if (gen != generation_) return;

        result_.genres = info.effectiveTags();
        for (const MbArtistRelation& rel : info.relations) {
            if (sameIdentifier(rel.mbid, seedMbid) ||
                sameIdentifier(rel.name, result_.seedArtist.name)) {
                continue;
            }
            const QString kind = directRelationKind(rel);
            if (!kind.isEmpty()) {
                mergeSideProject(result_.sideProjects, rel.mbid, rel.name, kind,
                                 QString());
            }
        }

        const QList<MbArtistRelation> members =
            extractBandMembers(info.relations);
        result_.sideProjectsLoading = !members.isEmpty();
        emit updated(result_);

        musicBrainz_->releaseGroups(
            seedMbid,
            [this, gen, members](const QList<MbReleaseGroup>& groups,
                                 const QString& releaseError) {
                if (gen != generation_) return;
                result_.releaseGroups = groups;
                result_.releasesError = releaseError;
                emit updated(result_);
                fetchNextMember(gen, members, 0);
            });
    });
}

void ExternalDiscoveryService::fetchNextMember(
    quint64 gen, const QList<MbArtistRelation>& members, int index) {
    if (gen != generation_) return;
    if (index >= members.size()) {
        result_.sideProjectsLoading = false;
        mbDone_ = true;
        finishIfDone();
        emit updated(result_);
        return;
    }

    const MbArtistRelation member = members.at(index);
    const QString seedMbid = result_.seedArtist.mbid;
    const QString seedName = result_.seedArtist.name;

    musicBrainz_->artistInfo(
        member.mbid,
        [this, gen, members, index, member, seedMbid, seedName](
            const MbArtistInfo& memberInfo) {
            if (gen != generation_) return;

            for (const MbArtistRelation& rel : memberInfo.relations) {
                if (sameIdentifier(rel.mbid, seedMbid) ||
                    sameIdentifier(rel.name, seedName)) {
                    continue;
                }
                if (!isSideProjectRelation(rel)) continue;
                mergeSideProject(result_.sideProjects, rel.mbid, rel.name,
                                 QStringLiteral("side_project"), member.name);
            }

            emit updated(result_);
            fetchNextMember(gen, members, index + 1);
        });
}

void ExternalDiscoveryService::fetchListenBrainzChain(quint64 gen,
                                                      const QString& seedMbid) {
    result_.similarLoading = true;
    emit updated(result_);

    listenBrainz_->similarViaLbRadio(
        seedMbid,
        [this, gen](const QList<LbSimilarArtist>& artists,
                    const QString& error) {
            if (gen != generation_) return;
            if (!error.isEmpty()) {
                if (!isListenBrainzNotFound(error)) {
                    result_.similarError = error;
                }
                result_.similarLoading = false;
                lbDone_ = true;
                finishIfDone();
                emit updated(result_);
                return;
            }

            const int count =
                std::min(kMaxSimilarArtists, static_cast<int>(artists.size()));
            for (int i = 0; i < count; ++i) {
                SimilarArtistDetails details;
                details.mbid = artists.at(i).mbid;
                details.name = artists.at(i).name;
                details.totalListenCount = artists.at(i).totalListenCount;
                result_.similarArtists.append(details);
            }

            if (result_.similarArtists.isEmpty()) {
                result_.similarLoading = false;
                lbDone_ = true;
                finishIfDone();
                emit updated(result_);
                return;
            }

            emit updated(result_);
            fetchNextSimilarDetails(gen, 0);
        },
        QStringLiteral("easy"), 5, 3);
}

void ExternalDiscoveryService::fetchNextSimilarDetails(quint64 gen, int index) {
    if (gen != generation_) return;
    if (index >= result_.similarArtists.size()) {
        result_.similarLoading = false;
        lbDone_ = true;
        finishIfDone();
        emit updated(result_);
        return;
    }

    const QString artistMbid = result_.similarArtists.at(index).mbid;
    listenBrainz_->topReleaseGroupsForArtist(
        artistMbid,
        [this, gen, index, artistMbid](const QList<LbReleaseGroup>& groups,
                                       const QString&) {
            if (gen != generation_) return;

            QList<LbReleaseGroup> preferred;
            for (const LbReleaseGroup& group : groups) {
                if (group.type.compare(QStringLiteral("Album"),
                                       Qt::CaseInsensitive) == 0 ||
                    group.type.compare(QStringLiteral("EP"),
                                       Qt::CaseInsensitive) == 0) {
                    preferred.append(group);
                }
            }
            if (preferred.isEmpty()) preferred = groups;
            if (preferred.size() > kMaxAlbumsPerArtist) {
                preferred = preferred.mid(0, kMaxAlbumsPerArtist);
            }
            result_.similarArtists[index].albums = preferred;

            listenBrainz_->topRecordingsForArtist(
                artistMbid,
                [this, gen, index](const QList<LbTopRecording>& recordings,
                                   const QString&) {
                    if (gen != generation_) return;

                    QList<LbTopRecording> topTracks = recordings;
                    if (topTracks.size() > kMaxTracksPerArtist) {
                        topTracks = topTracks.mid(0, kMaxTracksPerArtist);
                    }
                    result_.similarArtists[index].tracks = topTracks;

                    if (result_.similarArtists[index].albums.isEmpty()) {
                        QSet<QString> seenReleases;
                        for (const LbTopRecording& rec : recordings) {
                            const QString relName = rec.releaseName.trimmed();
                            const QString key = relName.toLower();
                            if (relName.isEmpty() || seenReleases.contains(key)) {
                                continue;
                            }
                            seenReleases.insert(key);

                            LbReleaseGroup synthesized;
                            synthesized.mbid = rec.releaseMbid;
                            synthesized.title = relName;
                            synthesized.totalListenCount = rec.totalListenCount;
                            result_.similarArtists[index].albums.append(
                                synthesized);
                            if (result_.similarArtists[index].albums.size() >=
                                kMaxAlbumsPerArtist) {
                                break;
                            }
                        }
                    }

                    result_.similarArtists[index].detailsLoaded = true;
                    emit updated(result_);
                    fetchNextSimilarDetails(gen, index + 1);
                });
        });
}
