#pragma once

// ============================================================================
// КОНТРАКТ (Этап 0) — ListeningStats
// История прослушиваний для статистики «Spotify Wrapped» и умных плейлистов
// (Strawberry-style smart lists: «Most played», «Last played»).
// События хранятся как (timestampMs, путь, снимок artist, прослушано мс) —
// снимок имени артиста сохраняет статистику корректной даже если теги/файл
// изменятся позже.
// Изменения — только по согласованию всей команды!
// Реализацию (хранение, JSON через nlohmann) пишет Алексей
// в src/stats/ListeningStats.cpp.
//
// Схема подключения (делает Никита в App):
//   connect(engine, &AudioEngine::mediaFinished, ...) -> stats.recordPlay(...)
// GUI только читает запросы top*/recentlyPlayed и не участвует в записи.
// ============================================================================

#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QtGlobal>

#include <filesystem>
#include <memory>

struct Track;  // include/library/Track.hpp — полный тип нужен только в .cpp

class ListeningStats : public QObject {
    Q_OBJECT
public:
    enum class Period { AllTime, Last7Days, Last30Days, ThisYear };
    Q_ENUM(Period)

    struct ArtistStat {
        QString artist;
        qint64 totalMs = 0;
        int playCount = 0;
    };

    struct TrackStat {
        std::filesystem::path path;
        qint64 totalMs = 0;
        int playCount = 0;
        qint64 lastPlayedMs = 0;
        // Сколько из этих прослушиваний доведено до конца (completed = 1).
        // Нужно движку рекомендаций, чтобы не делать отдельный запрос на трек.
        int completedCount = 0;
    };

    // По умолчанию — AppDataLocation/stats.db.
    explicit ListeningStats(QObject* parent = nullptr);

    // Явный путь к БД: тесты и будущий портативный режим.
    explicit ListeningStats(const std::filesystem::path& dbFile,
                            QObject* parent = nullptr);
    ~ListeningStats() override;

    // true, если БД открыта и схема мигрирована; иначе статистика
    // работает в режиме «недоступна» (запросы возвращают пустые значения).
    bool isReady() const;
    QString lastError() const;

    // Запись события (время = текущее); listenedMs — реально прослушано.
    void recordPlay(const Track& track, qint64 listenedMs);

    // Явная метка времени — для тестов и импорта истории.
    void recordPlay(const Track& track, qint64 listenedMs, qint64 timestampMs);

    // Пошаговая запись текущей сессии для статистики в реальном времени:
    // insertPlay создаёт строку события и возвращает её id, updatePlay
    // обновляет listened_ms/completed той же строки без роста числа
    // прослушиваний, removePlay удаляет ещё не завершённую сессию.
    qint64 insertPlay(const Track& track, qint64 listenedMs, qint64 timestampMs);
    bool updatePlay(qint64 playId, const Track& track, qint64 listenedMs);
    bool removePlay(qint64 playId);

    // Wrapped-экран: топ артистов за период.
    QList<ArtistStat> topArtists(Period period, int n) const;

    // Smart list «Most played»: GUI разрешает path -> Track через MusicLibrary.
    QList<TrackStat> topTracks(Period period, int n) const;

    // Smart list «Last played» (сортировка по lastPlayedMs убыв.).
    QList<TrackStat> recentlyPlayed(Period period, int n) const;

    int playCountFor(const std::filesystem::path& file) const;

    qint64 totalListeningMs(Period period) const;
    int totalPlays(Period period) const;

    // Доля прослушиваний, доведённых до конца (completed), от всех событий
    // этого файла за период. 0.0 — событий нет или ни одно не завершено.
    double completionRate(const std::filesystem::path& file, Period period) const;

    // Топ тегов/жанров за период: (тег, суммарное прослушанное время).
    // n < 0 — без ограничения, n == 0 — пустой список.
    QList<QPair<QString, qint64>> topTags(Period period, int n) const;

    // Удаляет историю прослушиваний (plays). Кэши API/текстов и теги остаются.
    bool clearHistory();

    // Удаляет события старше days дней. days <= 0 — отказ (используйте
    // clearHistory() для полной очистки).
    bool pruneOlderThan(qint64 days);

    // Обслуживание БД после массовых удалений. Не меняет данные.
    bool vacuum();

    bool save(const std::filesystem::path& file) const;  // stats.json
    bool load(const std::filesystem::path& file);

signals:
    void statsChanged();  // после recordPlay()/save()/load()

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
