#pragma once

// ============================================================================
// ExternalDiscoveryService — оркестратор внешнего поиска (MusicBrainz +
// ListenBrainz) для выбранного seed-артиста.
//
// После поиска seed-артиста в MusicBrainz запускает две независимые
// последовательные цепочки (у MusicBrainz и ListenBrainz свои HttpClient и
// RateLimiter):
//   1. MusicBrainz: artistInfo (жанры + связи) -> releaseGroups -> обход до 3
//      участников группы для поиска сайд-проектов.
//   2. ListenBrainz: similarViaLbRadio -> для каждого похожего артиста
//      topReleaseGroupsForArtist + topRecordingsForArtist.
//
// Все колбэки защищены поколением (generation_), чтобы отмена или новый
// запрос полностью подавляли устаревшие ответы.
// ============================================================================

#include "api/ListenBrainzClient.hpp"
#include "api/MusicBrainzClient.hpp"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

struct ArtistSideProject {
    QString mbid;
    QString name;
    QString relation;   // "subgroup" | "collaboration" | "member" | "side_project"
    QString viaMember;  // имя участника группы, через которого найден сайд-проект
};

struct SimilarArtistDetails {
    QString mbid;
    QString name;
    qint64 totalListenCount = 0;
    QList<LbReleaseGroup> albums;
    QList<LbTopRecording> tracks;
    bool detailsLoaded = false;
};

struct ArtistDiscoveryResult {
    QString queryArtist;
    bool loading = false;
    bool seedFound = false;
    QString seedError;
    MbArtistMatch seedArtist;
    QStringList genres;
    QList<MbReleaseGroup> releaseGroups;
    QString releasesError;
    QList<ArtistSideProject> sideProjects;
    bool sideProjectsLoading = false;
    bool listenBrainzEnabled = false;
    bool similarLoading = false;
    QString similarError;
    QList<SimilarArtistDetails> similarArtists;

    QStringList allRelatedArtistNames() const;
};

class ExternalDiscoveryService : public QObject {
    Q_OBJECT
public:
    ExternalDiscoveryService(MusicBrainzClient* musicBrainz,
                             ListenBrainzClient* listenBrainz,
                             QObject* parent = nullptr);

    void fetch(const QString& artistName);
    void cancel();

    const ArtistDiscoveryResult& result() const;

signals:
    void updated(const ArtistDiscoveryResult& result);

private:
    void fetchMusicBrainzChain(quint64 gen, const QString& seedMbid);
    void fetchNextMember(quint64 gen, const QList<MbArtistRelation>& members,
                         int index);
    void fetchListenBrainzChain(quint64 gen, const QString& seedMbid);
    void fetchNextSimilarDetails(quint64 gen, int index);
    void finishIfDone();

    MusicBrainzClient* musicBrainz_ = nullptr;
    ListenBrainzClient* listenBrainz_ = nullptr;
    ArtistDiscoveryResult result_;
    quint64 generation_ = 0;
    bool mbDone_ = true;
    bool lbDone_ = true;
};
