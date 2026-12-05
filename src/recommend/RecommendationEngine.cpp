#include "recommend/RecommendationEngine.hpp"

#include "library/MusicLibrary.hpp"
#include "stats/StatsDatabase.hpp"

#include <QDateTime>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <climits>
#include <cmath>
#include <functional>

namespace {

constexpr double kJitterAmplitude = 0.02;
constexpr double kDayMs = 24.0 * 60.0 * 60.0 * 1000.0;

QString normalize(const QString& value) {
    return value.toLower().trimmed().simplified();
}

// Жанр в Track — одна строка, но теги часто пишут через запятую/слэш.
QStringList tagsForTrack(const Track& track) {
    QStringList result;
    static const QRegularExpression separators(QStringLiteral("[,;/|]"));
    const QStringList parts = track.genre.split(separators, Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        const QString tag = normalize(part);
        if (!tag.isEmpty() && !result.contains(tag)) result.append(tag);
    }
    return result;
}

QString pathKey(const std::filesystem::path& path) {
    return pathToDb(path);
}

quint32 fnv1a(const QString& text, quint32 seed) {
    quint32 hash = 2166136261u ^ seed;
    for (const QChar ch : text) {
        hash ^= static_cast<quint32>(ch.unicode());
        hash *= 16777619u;
    }
    return hash;
}

// Детерминированный «шум» ±2%: полки не выглядят клонами при равных score,
// но одинаковый вход и seed всегда дают одинаковый порядок.
double jitter(const QString& key, quint32 seed) {
    const quint32 hash = fnv1a(key, seed);
    const double unit = static_cast<double>(hash % 1001u) / 1000.0;
    return (unit * 2.0 - 1.0) * kJitterAmplitude;
}

struct Scored {
    const Track* track = nullptr;
    QString key;
    QString artistKey;
    QString albumKey;
    QStringList tags;
    double score = 0.0;
    double artistAffinity = 0.0;
    double albumAffinity = 0.0;
    double tagSimilarity = 0.0;
    bool novelty = false;
    bool external = false;
    QString matchedTag;
    QString matchedTagLabel;
    qint64 lastModifiedMs = 0;
};

struct Context {
    QHash<QString, qint64> artistMs30;
    qint64 maxArtistMs = 0;
    QHash<QString, qint64> albumMs30;
    qint64 maxAlbumMs = 0;
    QHash<QString, ListeningStats::TrackStat> stats30;
    QHash<QString, ListeningStats::TrackStat> statsAll;
    QHash<QString, qint64> tagMs;
    QHash<QString, QString> tagLabels;
    QStringList topTagKeys;
    QSet<QString> seedArtistKeys;
    QStringList seedArtists;
    QSet<QString> externalArtists;
};

Context collectContext(const std::vector<Track>& tracks, const ListeningStats& stats,
                       const QHash<QString, QStringList>& external) {
    Context ctx;

    QHash<QString, const Track*> byPath;
    byPath.reserve(static_cast<int>(tracks.size()));
    for (const Track& track : tracks) byPath.insert(pathKey(track.path), &track);

    const auto artists = stats.topArtists(ListeningStats::Period::Last30Days, -1);
    for (const auto& artist : artists) {
        const QString key = normalize(artist.artist);
        if (key.isEmpty()) continue;
        ctx.artistMs30.insert(key, artist.totalMs);
        ctx.maxArtistMs = std::max(ctx.maxArtistMs, artist.totalMs);
        if (ctx.seedArtists.size() < 3 && artist.totalMs > 0) {
            ctx.seedArtists.append(artist.artist);
            ctx.seedArtistKeys.insert(key);
        }
    }

    const auto tracks30 = stats.topTracks(ListeningStats::Period::Last30Days, -1);
    for (const auto& stat : tracks30) {
        const QString key = pathKey(stat.path);
        ctx.stats30.insert(key, stat);

        const auto it = byPath.constFind(key);
        if (it == byPath.constEnd()) continue;
        const QString albumKey = normalize(it.value()->album);
        if (albumKey.isEmpty()) continue;
        ctx.albumMs30[albumKey] += stat.totalMs;
        ctx.maxAlbumMs = std::max(ctx.maxAlbumMs, ctx.albumMs30.value(albumKey));
    }

    const auto tracksAll = stats.topTracks(ListeningStats::Period::AllTime, -1);
    for (const auto& stat : tracksAll) {
        ctx.statsAll.insert(pathKey(stat.path), stat);
    }

    const auto tags = stats.topTags(ListeningStats::Period::Last30Days, -1);
    for (const auto& entry : tags) {
        const QString key = normalize(entry.first);
        if (key.isEmpty()) continue;
        ctx.tagMs[key] += entry.second;
        ctx.tagLabels.insert(key, entry.first.trimmed());
        ctx.topTagKeys.append(key);
    }

    for (auto it = external.constBegin(); it != external.constEnd(); ++it) {
        for (const QString& name : it.value()) {
            const QString key = normalize(name);
            if (!key.isEmpty()) ctx.externalArtists.insert(key);
        }
    }

    return ctx;
}

QList<Scored> scoreTracks(const std::vector<Track>& tracks, const Context& ctx,
                          const std::filesystem::path& currentPath,
                          quint32 seed) {
    QList<Scored> out;
    out.reserve(static_cast<int>(tracks.size()));

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const QString currentKey = currentPath.empty() ? QString() : pathKey(currentPath);

    for (const Track& track : tracks) {
        if (track.path.empty()) continue;
        const QString key = pathKey(track.path);
        if (!currentKey.isEmpty() && key == currentKey) continue;

        const QFileInfo info(key);
        if (!info.isFile()) continue;

        Scored scored;
        scored.track = &track;
        scored.key = key;
        scored.artistKey = normalize(track.artist);
        scored.albumKey = normalize(track.album);
        scored.tags = tagsForTrack(track);
        scored.lastModifiedMs = info.lastModified().toMSecsSinceEpoch();

        if (ctx.maxArtistMs > 0 && !scored.artistKey.isEmpty()) {
            scored.artistAffinity =
                static_cast<double>(ctx.artistMs30.value(scored.artistKey)) /
                static_cast<double>(ctx.maxArtistMs);
        }
        if (ctx.maxAlbumMs > 0 && !scored.albumKey.isEmpty()) {
            scored.albumAffinity =
                static_cast<double>(ctx.albumMs30.value(scored.albumKey)) /
                static_cast<double>(ctx.maxAlbumMs);
        }

        qint64 matchedWeight = -1;
        int matchedCount = 0;
        for (const QString& tag : scored.tags) {
            const auto it = ctx.tagMs.constFind(tag);
            if (it == ctx.tagMs.constEnd()) continue;
            ++matchedCount;
            if (it.value() > matchedWeight) {
                matchedWeight = it.value();
                scored.matchedTag = tag;
                scored.matchedTagLabel = ctx.tagLabels.value(tag, tag);
            }
        }
        if (!scored.tags.isEmpty()) {
            scored.tagSimilarity =
                static_cast<double>(matchedCount) / static_cast<double>(scored.tags.size());
        }

        const ListeningStats::TrackStat all = ctx.statsAll.value(key);
        scored.novelty = all.playCount == 0;

        double completion = 0.0;
        const auto stat30It = ctx.stats30.constFind(key);
        if (stat30It != ctx.stats30.constEnd() && stat30It->playCount > 0) {
            completion = static_cast<double>(stat30It->completedCount) /
                         static_cast<double>(stat30It->playCount);
        }

        double recentPenalty = 0.0;
        if (all.playCount > 0 && all.lastPlayedMs > 0) {
            const double days = static_cast<double>(nowMs - all.lastPlayedMs) / kDayMs;
            if (days >= 0.0 && days <= 14.0) recentPenalty = std::exp(-days / 7.0);
        }

        scored.external = ctx.externalArtists.contains(scored.artistKey);

        double score = 0.30 * scored.artistAffinity +
                       0.20 * scored.tagSimilarity +
                       0.10 * scored.albumAffinity +
                       0.15 * (scored.novelty ? 1.0 : 0.0) +
                       0.15 * completion +
                       0.10 * (scored.external ? 1.0 : 0.0) -
                       0.25 * recentPenalty +
                       jitter(key, seed);
        scored.score = std::clamp(score, 0.0, 1.0);

        out.append(scored);
    }

    return out;
}

QString reasonFor(const Scored& scored, const Context& ctx) {
    if (scored.novelty) return QStringLiteral("Вы ещё не слушали этот трек");
    if (scored.artistAffinity > 0.0 && ctx.seedArtistKeys.contains(scored.artistKey) &&
        !scored.track->artist.isEmpty()) {
        return QStringLiteral("Потому что вы часто слушаете %1").arg(scored.track->artist);
    }
    if (scored.external) return QStringLiteral("Похоже на любимых исполнителей");
    if (scored.tagSimilarity > 0.0 && !scored.matchedTagLabel.isEmpty()) {
        return QStringLiteral("Совпадение по жанру %1").arg(scored.matchedTagLabel);
    }
    return QStringLiteral("Из вашей библиотеки");
}

// Диверсификация: сначала не больше 2 треков артиста и 1 альбома, затем
// ограничения постепенно ослабляются — иначе маленькая библиотека давала бы
// пустые полки.
QList<const Scored*> diversify(const QList<const Scored*>& sorted, int limit) {
    if (sorted.isEmpty() || limit <= 0) return {};

    const QList<QPair<int, int>> levels = {
        {2, 1}, {3, 2}, {4, 3}, {INT_MAX, INT_MAX}};
    const int target = std::min(limit, static_cast<int>(sorted.size()));

    QList<const Scored*> best;
    for (const auto& level : levels) {
        QList<const Scored*> out;
        QHash<QString, int> byArtist;
        QHash<QString, int> byAlbum;

        for (const Scored* scored : sorted) {
            const QString artistKey =
                scored->artistKey.isEmpty() ? scored->key : scored->artistKey;
            if (byArtist.value(artistKey) >= level.first) continue;
            if (!scored->albumKey.isEmpty() &&
                byAlbum.value(scored->albumKey) >= level.second) {
                continue;
            }

            out.append(scored);
            ++byArtist[artistKey];
            if (!scored->albumKey.isEmpty()) ++byAlbum[scored->albumKey];
            if (out.size() >= limit) break;
        }

        best = out;
        if (best.size() >= target) break;
    }
    return best;
}

}  // namespace

RecommendationEngine::RecommendationEngine(const MusicLibrary& library,
                                           const ListeningStats& stats)
    : tracks_(&library.tracks()), stats_(stats) {}

RecommendationEngine::RecommendationEngine(const std::vector<Track>& tracks,
                                           const ListeningStats& stats)
    : tracks_(&tracks), stats_(stats) {}

const std::vector<Track>& RecommendationEngine::tracks() const {
    static const std::vector<Track> empty;
    return tracks_ != nullptr ? *tracks_ : empty;
}

void RecommendationEngine::setExternalSimilarArtists(
    const QHash<QString, QStringList>& similar) {
    externalSimilar_ = similar;
}

void RecommendationEngine::setCurrentTrack(const std::filesystem::path& path) {
    currentPath_ = path;
}

void RecommendationEngine::setSeed(quint32 seed) {
    seed_ = seed;
}

QList<RecommendationShelf> RecommendationEngine::build() const {
    QList<RecommendationShelf> shelves;
    const std::vector<Track>& source = tracks();
    if (source.empty()) return shelves;

    const Context ctx = collectContext(source, stats_, externalSimilar_);
    QList<Scored> scored = scoreTracks(source, ctx, currentPath_, seed_);
    if (scored.isEmpty()) return shelves;

    std::sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.key < b.key;
    });

    auto makeShelf = [&shelves](const QString& id, const QString& title,
                                const QString& subtitle,
                                const QList<const Scored*>& candidates,
                                const std::function<QString(const Scored&)>& reason) {
        if (candidates.isEmpty()) return;
        const QList<const Scored*> picked = diversify(candidates, kShelfLimit);
        if (picked.isEmpty()) return;

        RecommendationShelf shelf;
        shelf.id = id;
        shelf.title = title;
        shelf.subtitle = subtitle;
        shelf.items.reserve(picked.size());
        for (const Scored* scoredItem : picked) {
            RecommendationItem item;
            item.track = *scoredItem->track;
            item.score = scoredItem->score;
            item.reason = reason(*scoredItem);
            item.source = QStringLiteral("local");
            shelf.items.append(item);
        }
        shelves.append(shelf);
    };

    // «Похоже на любимое»: любимые артисты, внешние похожие и общие жанры.
    QList<const Scored*> similar;
    for (const Scored& scoredItem : scored) {
        if (scoredItem.artistAffinity > 0.0 || scoredItem.external ||
            scoredItem.tagSimilarity > 0.0) {
            similar.append(&scoredItem);
        }
    }
    const QString similarSubtitle = ctx.seedArtists.isEmpty()
        ? QStringLiteral("На основе ваших жанров")
        : QStringLiteral("По мотивам %1").arg(ctx.seedArtists.first());
    makeShelf(QStringLiteral("similar"), QStringLiteral("Похоже на любимое"),
              similarSubtitle, similar,
              [&ctx](const Scored& scoredItem) { return reasonFor(scoredItem, ctx); });

    // «Любимые жанры»: треки с тегами из топа пользователя.
    QList<const Scored*> genres;
    for (const Scored& scoredItem : scored) {
        if (scoredItem.tagSimilarity > 0.0) genres.append(&scoredItem);
    }
    QStringList genreLabels;
    for (const QString& key : ctx.topTagKeys) {
        if (genreLabels.size() == 3) break;
        genreLabels.append(ctx.tagLabels.value(key, key));
    }
    makeShelf(QStringLiteral("genres"), QStringLiteral("Любимые жанры"),
              genreLabels.join(QStringLiteral(", ")), genres,
              [&ctx](const Scored& scoredItem) { return reasonFor(scoredItem, ctx); });

    // «Для вечера»: спокойные жанры; при отсутствии тегов полка просто пустая.
    static const QSet<QString> kEveningTags = {
        QStringLiteral("ambient"),   QStringLiteral("chillout"),
        QStringLiteral("downtempo"), QStringLiteral("jazz"),
        QStringLiteral("lo-fi"),     QStringLiteral("lofi"),
        QStringLiteral("acoustic"),  QStringLiteral("classical"),
        QStringLiteral("soul"),      QStringLiteral("blues")};
    QList<const Scored*> evening;
    for (const Scored& scoredItem : scored) {
        bool matches = false;
        for (const QString& tag : scoredItem.tags) {
            if (kEveningTags.contains(tag)) {
                matches = true;
                break;
            }
        }
        if (matches) evening.append(&scoredItem);
    }
    makeShelf(QStringLiteral("evening"), QStringLiteral("Для вечера"),
              QStringLiteral("Спокойные жанры"), evening,
              [&ctx](const Scored& scoredItem) {
                  return scoredItem.matchedTagLabel.isEmpty()
                      ? reasonFor(scoredItem, ctx)
                      : QStringLiteral("Для вечера: %1").arg(scoredItem.matchedTagLabel);
              });

    // «Новое из библиотеки»: ещё не прослушанные треки.
    QList<const Scored*> fresh;
    for (const Scored& scoredItem : scored) {
        if (scoredItem.novelty) fresh.append(&scoredItem);
    }
    std::sort(fresh.begin(), fresh.end(), [](const Scored* a, const Scored* b) {
        if (a->tagSimilarity != b->tagSimilarity) {
            return a->tagSimilarity > b->tagSimilarity;
        }
        if (a->lastModifiedMs != b->lastModifiedMs) {
            return a->lastModifiedMs > b->lastModifiedMs;
        }
        return a->key < b->key;
    });
    makeShelf(QStringLiteral("new"), QStringLiteral("Новое из библиотеки"),
              QStringLiteral("Вы ещё это не слушали"), fresh,
              [](const Scored&) {
                  return QStringLiteral("Вы ещё не слушали этот трек");
              });

    return shelves;
}
