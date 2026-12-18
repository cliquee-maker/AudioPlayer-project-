#include "stats/ListeningStats.hpp"

#include "library/Track.hpp"
#include "stats/StatsDatabase.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QDebug>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <utility>

namespace {

qint64 periodStartMs(ListeningStats::Period period) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    switch (period) {
    case ListeningStats::Period::Last7Days:
        return now - 7LL * 24 * 60 * 60 * 1000;
    case ListeningStats::Period::Last30Days:
        return now - 30LL * 24 * 60 * 60 * 1000;
    case ListeningStats::Period::ThisYear: {
        QDateTime year = QDateTime::currentDateTime();
        year.setDate(QDate(year.date().year(), 1, 1));
        year.setTime(QTime(0, 0));
        return year.toMSecsSinceEpoch();
    }
    case ListeningStats::Period::AllTime:
    default:
        return 0;
    }
}

QString queryError(const QSqlQuery& query) {
    return query.lastError().text();
}

// QVariant с null-QString уходит в SQLite как NULL, а колонки plays объявлены
// NOT NULL. Пустая строка и отсутствующее значение для статистики равнозначны.
QString nonNullText(const QString& text) {
    return text.isNull() ? QStringLiteral("") : text;
}

}  // namespace

struct ListeningStats::Impl {
    explicit Impl(std::filesystem::path file) : database(std::move(file)) {}

    StatsDatabase database;
    QString lastError;
    bool ready = false;
};

ListeningStats::ListeningStats(QObject* parent)
    : ListeningStats(pathFromDb(StatsDatabase::defaultPath()), parent) {}

ListeningStats::ListeningStats(const std::filesystem::path& dbFile, QObject* parent)
    : QObject(parent), impl_(std::make_unique<Impl>(dbFile)) {
    QString error;
    if (!impl_->database.open(&error)) {
        impl_->lastError = error;
        qWarning() << "ListeningStats: не удалось открыть БД статистики:" << error;
        return;
    }
    if (!impl_->database.migrate(&error)) {
        impl_->lastError = error;
        qWarning() << "ListeningStats: не удалось применить схему статистики:" << error;
        return;
    }
    impl_->ready = true;
}

ListeningStats::~ListeningStats() = default;

bool ListeningStats::isReady() const {
    return impl_ != nullptr && impl_->ready;
}

QString ListeningStats::lastError() const {
    return impl_ != nullptr ? impl_->lastError : QString();
}

void ListeningStats::recordPlay(const Track& track, qint64 listenedMs) {
    recordPlay(track, listenedMs, QDateTime::currentMSecsSinceEpoch());
}

void ListeningStats::recordPlay(const Track& track, qint64 listenedMs, qint64 timestampMs) {
    insertPlay(track, listenedMs, timestampMs);
}

qint64 ListeningStats::insertPlay(const Track& track, qint64 listenedMs, qint64 timestampMs) {
    if (!isReady()) return -1;

    if (track.path.empty()) {
        qWarning() << "ListeningStats::recordPlay: пустой путь, событие пропущено";
        return -1;
    }

    const qint64 listened = std::max<qint64>(0, listenedMs);
    const qint64 startedAt = timestampMs > 0 ? timestampMs
                                             : QDateTime::currentMSecsSinceEpoch();
    const bool completed =
        track.durationMs > 0 && listened >= (track.durationMs * 9) / 10;

    QSqlDatabase database = impl_->database.db();
    if (!database.transaction()) {
        impl_->lastError = database.lastError().text();
        return -1;
    }

    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO plays(track_path, title, artist, album, started_at_ms,"
        "                  listened_ms, duration_ms, completed) "
        "VALUES (:path, :title, :artist, :album, :started, :listened, :duration, :completed)"));
    query.bindValue(QStringLiteral(":path"), pathToDb(track.path));
    query.bindValue(QStringLiteral(":title"), nonNullText(track.title));
    query.bindValue(QStringLiteral(":artist"), nonNullText(track.artist));
    query.bindValue(QStringLiteral(":album"), nonNullText(track.album));
    query.bindValue(QStringLiteral(":started"), startedAt);
    query.bindValue(QStringLiteral(":listened"), listened);
    query.bindValue(QStringLiteral(":duration"), std::max<qint64>(0, track.durationMs));
    query.bindValue(QStringLiteral(":completed"), completed ? 1 : 0);

    if (!query.exec()) {
        impl_->lastError = queryError(query);
        database.rollback();
        qWarning() << "ListeningStats::recordPlay:" << impl_->lastError;
        return -1;
    }

    // Снимок жанра для topTags(): источник 'taglib', как и при сканировании
    // библиотеки. Пустой жанр не трогает уже сохранённые теги — Track мог быть
    // создан без метаданных.
    const QString genre = track.genre.trimmed();
    if (!genre.isEmpty()) {
        QSqlQuery clearTags(database);
        clearTags.prepare(QStringLiteral(
            "DELETE FROM track_tags WHERE track_path = :path AND source = 'taglib'"));
        clearTags.bindValue(QStringLiteral(":path"), pathToDb(track.path));
        if (!clearTags.exec()) {
            qWarning() << "ListeningStats::recordPlay: не удалось обновить теги:"
                       << queryError(clearTags);
        } else {
            QSqlQuery insertTag(database);
            insertTag.prepare(QStringLiteral(
                "INSERT OR IGNORE INTO track_tags(track_path, tag, source) "
                "VALUES (:path, :tag, 'taglib')"));
            insertTag.bindValue(QStringLiteral(":path"), pathToDb(track.path));
            insertTag.bindValue(QStringLiteral(":tag"), genre);
            if (!insertTag.exec()) {
                qWarning() << "ListeningStats::recordPlay: не удалось сохранить тег:"
                           << queryError(insertTag);
            }
        }
    }

    if (!database.commit()) {
        impl_->lastError = database.lastError().text();
        database.rollback();
        qWarning() << "ListeningStats::recordPlay:" << impl_->lastError;
        return -1;
    }

    const qint64 playId = query.lastInsertId().toLongLong();
    emit statsChanged();
    return playId;
}

bool ListeningStats::updatePlay(qint64 playId, const Track& track, qint64 listenedMs) {
    if (!isReady() || playId <= 0) return false;

    const qint64 listened = std::max<qint64>(0, listenedMs);
    const bool completed =
        track.durationMs > 0 && listened >= (track.durationMs * 9) / 10;

    QSqlQuery query(impl_->database.db());
    query.prepare(QStringLiteral(
        "UPDATE plays SET listened_ms = :listened, completed = :completed,"
        "                 duration_ms = CASE WHEN duration_ms <= 0 AND :duration > 0"
        "                                   THEN :duration ELSE duration_ms END"
        " WHERE id = :id"));
    query.bindValue(QStringLiteral(":listened"), listened);
    query.bindValue(QStringLiteral(":completed"), completed ? 1 : 0);
    query.bindValue(QStringLiteral(":duration"), std::max<qint64>(0, track.durationMs));
    query.bindValue(QStringLiteral(":id"), playId);
    if (!query.exec()) {
        impl_->lastError = queryError(query);
        qWarning() << "ListeningStats::updatePlay:" << impl_->lastError;
        return false;
    }
    if (query.numRowsAffected() <= 0) return false;
    emit statsChanged();
    return true;
}

bool ListeningStats::removePlay(qint64 playId) {
    if (!isReady() || playId <= 0) return false;

    QSqlQuery query(impl_->database.db());
    query.prepare(QStringLiteral("DELETE FROM plays WHERE id = :id"));
    query.bindValue(QStringLiteral(":id"), playId);
    if (!query.exec()) {
        impl_->lastError = queryError(query);
        qWarning() << "ListeningStats::removePlay:" << impl_->lastError;
        return false;
    }
    if (query.numRowsAffected() > 0) emit statsChanged();
    return true;
}

QList<ListeningStats::ArtistStat> ListeningStats::topArtists(Period period, int n) const {
    QList<ArtistStat> out;
    if (!isReady() || n == 0) return out;

    QSqlQuery query(impl_->database.db());
    QString sql = QStringLiteral(
        "SELECT artist, SUM(listened_ms) AS total_ms, COUNT(*) AS play_count "
        "FROM plays "
        "WHERE started_at_ms >= :start AND artist <> '' "
        "GROUP BY artist "
        "ORDER BY total_ms DESC, play_count DESC");
    if (n > 0) sql += QStringLiteral(" LIMIT :n");
    if (!query.prepare(sql)) {
        impl_->lastError = queryError(query);
        return out;
    }
    query.bindValue(QStringLiteral(":start"), periodStartMs(period));
    if (n > 0) query.bindValue(QStringLiteral(":n"), n);

    if (!query.exec()) {
        impl_->lastError = queryError(query);
        return out;
    }
    while (query.next()) {
        ArtistStat stat;
        stat.artist = query.value(0).toString();
        stat.totalMs = query.value(1).toLongLong();
        stat.playCount = query.value(2).toInt();
        out.append(stat);
    }
    return out;
}

QList<ListeningStats::TrackStat> ListeningStats::topTracks(Period period, int n) const {
    QList<TrackStat> out;
    if (!isReady() || n == 0) return out;

    QSqlQuery query(impl_->database.db());
    QString sql = QStringLiteral(
        "SELECT track_path, SUM(listened_ms) AS total_ms, COUNT(*) AS play_count, "
        "       MAX(started_at_ms) AS last_played_ms, "
        "       COALESCE(SUM(completed), 0) AS completed_count "
        "FROM plays "
        "WHERE started_at_ms >= :start "
        "GROUP BY track_path "
        "ORDER BY play_count DESC, total_ms DESC");
    if (n > 0) sql += QStringLiteral(" LIMIT :n");
    if (!query.prepare(sql)) {
        impl_->lastError = queryError(query);
        return out;
    }
    query.bindValue(QStringLiteral(":start"), periodStartMs(period));
    if (n > 0) query.bindValue(QStringLiteral(":n"), n);

    if (!query.exec()) {
        impl_->lastError = queryError(query);
        return out;
    }
    while (query.next()) {
        TrackStat stat;
        stat.path = pathFromDb(query.value(0).toString());
        stat.totalMs = query.value(1).toLongLong();
        stat.playCount = query.value(2).toInt();
        stat.lastPlayedMs = query.value(3).toLongLong();
        stat.completedCount = query.value(4).toInt();
        out.append(stat);
    }
    return out;
}

QList<ListeningStats::TrackStat> ListeningStats::recentlyPlayed(Period period, int n) const {
    QList<TrackStat> out;
    if (!isReady() || n == 0) return out;

    QSqlQuery query(impl_->database.db());
    QString sql = QStringLiteral(
        "SELECT track_path, SUM(listened_ms) AS total_ms, COUNT(*) AS play_count, "
        "       MAX(started_at_ms) AS last_played_ms, "
        "       COALESCE(SUM(completed), 0) AS completed_count "
        "FROM plays "
        "WHERE started_at_ms >= :start "
        "GROUP BY track_path "
        "ORDER BY last_played_ms DESC");
    if (n > 0) sql += QStringLiteral(" LIMIT :n");
    if (!query.prepare(sql)) {
        impl_->lastError = queryError(query);
        return out;
    }
    query.bindValue(QStringLiteral(":start"), periodStartMs(period));
    if (n > 0) query.bindValue(QStringLiteral(":n"), n);

    if (!query.exec()) {
        impl_->lastError = queryError(query);
        return out;
    }
    while (query.next()) {
        TrackStat stat;
        stat.path = pathFromDb(query.value(0).toString());
        stat.totalMs = query.value(1).toLongLong();
        stat.playCount = query.value(2).toInt();
        stat.lastPlayedMs = query.value(3).toLongLong();
        stat.completedCount = query.value(4).toInt();
        out.append(stat);
    }
    return out;
}

int ListeningStats::playCountFor(const std::filesystem::path& file) const {
    if (!isReady()) return 0;

    QSqlQuery query(impl_->database.db());
    query.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM plays WHERE track_path = :path"));
    query.bindValue(QStringLiteral(":path"), pathToDb(file));
    if (!query.exec() || !query.next()) {
        impl_->lastError = queryError(query);
        return 0;
    }
    return query.value(0).toInt();
}

qint64 ListeningStats::totalListeningMs(Period period) const {
    if (!isReady()) return 0;

    QSqlQuery query(impl_->database.db());
    query.prepare(QStringLiteral(
        "SELECT COALESCE(SUM(listened_ms), 0) FROM plays WHERE started_at_ms >= :start"));
    query.bindValue(QStringLiteral(":start"), periodStartMs(period));
    if (!query.exec() || !query.next()) {
        impl_->lastError = queryError(query);
        return 0;
    }
    return query.value(0).toLongLong();
}

int ListeningStats::totalPlays(Period period) const {
    if (!isReady()) return 0;

    QSqlQuery query(impl_->database.db());
    query.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM plays WHERE started_at_ms >= :start"));
    query.bindValue(QStringLiteral(":start"), periodStartMs(period));
    if (!query.exec() || !query.next()) {
        impl_->lastError = queryError(query);
        return 0;
    }
    return query.value(0).toInt();
}

double ListeningStats::completionRate(const std::filesystem::path& file,
                                      Period period) const {
    if (!isReady() || file.empty()) return 0.0;

    QSqlQuery query(impl_->database.db());
    query.prepare(QStringLiteral(
        "SELECT COUNT(*), COALESCE(SUM(completed), 0) "
        "FROM plays WHERE track_path = :path AND started_at_ms >= :start"));
    query.bindValue(QStringLiteral(":path"), pathToDb(file));
    query.bindValue(QStringLiteral(":start"), periodStartMs(period));
    if (!query.exec() || !query.next()) {
        impl_->lastError = queryError(query);
        return 0.0;
    }

    const double total = query.value(0).toDouble();
    if (total <= 0.0) return 0.0;
    const double completed = query.value(1).toDouble();
    return std::clamp(completed / total, 0.0, 1.0);
}

QList<QPair<QString, qint64>> ListeningStats::topTags(Period period, int n) const {
    QList<QPair<QString, qint64>> out;
    if (!isReady() || n == 0) return out;

    QSqlQuery query(impl_->database.db());
    QString sql = QStringLiteral(
        "SELECT tt.tag, SUM(p.listened_ms) AS total_ms "
        "FROM plays p "
        "JOIN track_tags tt ON tt.track_path = p.track_path "
        "WHERE p.started_at_ms >= :start AND tt.tag <> '' "
        "GROUP BY tt.tag "
        "ORDER BY total_ms DESC, tt.tag");
    if (n > 0) sql += QStringLiteral(" LIMIT :n");
    if (!query.prepare(sql)) {
        impl_->lastError = queryError(query);
        return out;
    }
    query.bindValue(QStringLiteral(":start"), periodStartMs(period));
    if (n > 0) query.bindValue(QStringLiteral(":n"), n);

    if (!query.exec()) {
        impl_->lastError = queryError(query);
        return out;
    }
    while (query.next()) {
        out.append({query.value(0).toString(), query.value(1).toLongLong()});
    }
    return out;
}

bool ListeningStats::clearHistory() {
    if (!isReady()) return false;

    QSqlDatabase database = impl_->database.db();
    if (!database.transaction()) {
        impl_->lastError = database.lastError().text();
        return false;
    }

    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("DELETE FROM plays"))) {
        impl_->lastError = queryError(query);
        database.rollback();
        return false;
    }
    if (!database.commit()) {
        impl_->lastError = database.lastError().text();
        database.rollback();
        return false;
    }

    emit statsChanged();
    return true;
}

bool ListeningStats::pruneOlderThan(qint64 days) {
    if (!isReady() || days <= 0) return false;

    const qint64 cutoff =
        QDateTime::currentMSecsSinceEpoch() - days * 24LL * 60 * 60 * 1000;

    QSqlDatabase database = impl_->database.db();
    if (!database.transaction()) {
        impl_->lastError = database.lastError().text();
        return false;
    }

    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "DELETE FROM plays WHERE started_at_ms < :cutoff"));
    query.bindValue(QStringLiteral(":cutoff"), cutoff);
    if (!query.exec()) {
        impl_->lastError = queryError(query);
        database.rollback();
        return false;
    }
    if (!database.commit()) {
        impl_->lastError = database.lastError().text();
        database.rollback();
        return false;
    }

    emit statsChanged();
    return true;
}

bool ListeningStats::vacuum() {
    if (!isReady()) return false;

    // VACUUM нельзя выполнять внутри транзакции, поэтому — отдельным запросом.
    QSqlQuery query(impl_->database.db());
    if (!query.exec(QStringLiteral("VACUUM"))) {
        impl_->lastError = queryError(query);
        return false;
    }
    return true;
}

bool ListeningStats::save(const std::filesystem::path& file) const {
    if (!isReady()) return false;
    if (file.empty()) return false;

    QSqlQuery query(impl_->database.db());
    if (!query.exec(QStringLiteral(
            "SELECT track_path, title, artist, album, started_at_ms, listened_ms,"
            "       duration_ms, completed "
            "FROM plays ORDER BY started_at_ms, id"))) {
        impl_->lastError = queryError(query);
        return false;
    }

    nlohmann::json root;
    root["version"] = 1;
    root["plays"] = nlohmann::json::array();
    while (query.next()) {
        nlohmann::json item;
        item["path"] = query.value(0).toString().toStdString();
        item["title"] = query.value(1).toString().toStdString();
        item["artist"] = query.value(2).toString().toStdString();
        item["album"] = query.value(3).toString().toStdString();
        item["startedAtMs"] = query.value(4).toLongLong();
        item["listenedMs"] = query.value(5).toLongLong();
        item["durationMs"] = query.value(6).toLongLong();
        item["completed"] = query.value(7).toInt() != 0;
        root["plays"].push_back(std::move(item));
    }

    const QString target = pathToDb(file);
    const QString dir = QFileInfo(target).absolutePath();
    if (!dir.isEmpty() && !QDir().mkpath(dir)) {
        impl_->lastError = QStringLiteral("не удалось создать каталог %1").arg(dir);
        return false;
    }

    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly)) {
        impl_->lastError = out.errorString();
        return false;
    }
    const std::string text = root.dump(2);
    if (out.write(text.data(), static_cast<qint64>(text.size())) !=
            static_cast<qint64>(text.size()) ||
        !out.commit()) {
        impl_->lastError = out.errorString();
        return false;
    }
    return true;
}

bool ListeningStats::load(const std::filesystem::path& file) {
    if (!isReady() || file.empty()) return false;

    QFile input(pathToDb(file));
    if (!input.open(QIODevice::ReadOnly)) {
        impl_->lastError = input.errorString();
        return false;
    }

    nlohmann::json root;
    try {
        root = nlohmann::json::parse(input.readAll().constData());
    } catch (const std::exception& exception) {
        impl_->lastError = QString::fromUtf8(exception.what());
        return false;
    }

    if (!root.is_object() || !root.contains("plays") || !root["plays"].is_array()) {
        impl_->lastError = QStringLiteral("неизвестный формат файла статистики");
        return false;
    }

    QSqlDatabase database = impl_->database.db();
    if (!database.transaction()) {
        impl_->lastError = database.lastError().text();
        return false;
    }

    QSqlQuery exists(database);
    exists.prepare(QStringLiteral(
        "SELECT 1 FROM plays "
        "WHERE started_at_ms = :started AND track_path = :path AND listened_ms = :listened "
        "LIMIT 1"));

    QSqlQuery insert(database);
    insert.prepare(QStringLiteral(
        "INSERT INTO plays(track_path, title, artist, album, started_at_ms,"
        "                  listened_ms, duration_ms, completed) "
        "VALUES (:path, :title, :artist, :album, :started, :listened, :duration, :completed)"));

    int imported = 0;
    for (const auto& item : root["plays"]) {
        if (!item.is_object()) continue;

        const QString path = QString::fromStdString(
            item.value("path", std::string()));
        if (path.isEmpty()) continue;

        const qint64 startedAt = item.value("startedAtMs", qint64(0));
        qint64 listened = item.value("listenedMs", qint64(0));
        if (listened < 0) listened = 0;

        exists.bindValue(QStringLiteral(":started"), startedAt);
        exists.bindValue(QStringLiteral(":path"), path);
        exists.bindValue(QStringLiteral(":listened"), listened);
        if (exists.exec() && exists.next()) continue;

        insert.bindValue(QStringLiteral(":path"), path);
        insert.bindValue(QStringLiteral(":title"),
                         QString::fromStdString(item.value("title", std::string())));
        insert.bindValue(QStringLiteral(":artist"),
                         QString::fromStdString(item.value("artist", std::string())));
        insert.bindValue(QStringLiteral(":album"),
                         QString::fromStdString(item.value("album", std::string())));
        insert.bindValue(QStringLiteral(":started"), startedAt);
        insert.bindValue(QStringLiteral(":listened"), listened);
        insert.bindValue(QStringLiteral(":duration"),
                         std::max<qint64>(0, item.value("durationMs", qint64(0))));
        insert.bindValue(QStringLiteral(":completed"),
                         item.value("completed", false) ? 1 : 0);

        if (!insert.exec()) {
            impl_->lastError = queryError(insert);
            database.rollback();
            return false;
        }
        ++imported;
    }

    if (!database.commit()) {
        impl_->lastError = database.lastError().text();
        database.rollback();
        return false;
    }

    if (imported > 0) emit statsChanged();
    return true;
}
