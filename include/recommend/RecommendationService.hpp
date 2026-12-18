#pragma once

// ============================================================================
// RecommendationService — QObject-обёртка над RecommendationEngine.
//
// Пересобирает полки по расписанию (по умолчанию каждые 2 часа) и отдаёт GUI
// готовые полки сигналом shelvesChanged(). Сеть в этом блоке не используется.
// ============================================================================

#include "recommend/RecommendationEngine.hpp"

#include <QObject>
#include <QTimer>

class MusicLibrary;
class ListeningStats;

class RecommendationService : public QObject {
    Q_OBJECT
public:
    static constexpr int kDefaultRefreshIntervalMs = 60 * 1000;  // временно 1 мин для теста

    RecommendationService(MusicLibrary& library, ListeningStats& stats,
                          QObject* parent = nullptr);
    ~RecommendationService() override = default;

    QList<RecommendationShelf> shelves() const;

    // Текущий трек исключается из рекомендаций при следующей сборке.
    void setCurrentTrack(const std::filesystem::path& path);

    // Внешние похожие исполнители из будущего блока D.
    void setExternalSimilarArtists(const QHash<QString, QStringList>& similar);

    // Интервал периодической пересборки (по умолчанию 2 часа).
    void setRefreshInterval(int ms);
    int refreshInterval() const;

    void start(int initialDelayMs = -1);
    void stop();

public slots:
    // Пересобрать немедленно, перезапустив таймер расписания.
    void refresh();

signals:
    void shelvesChanged();

private:
    void rebuild();

    RecommendationEngine engine_;
    QTimer timer_;
    QList<RecommendationShelf> shelves_;
    int refreshIntervalMs_ = kDefaultRefreshIntervalMs;
};
