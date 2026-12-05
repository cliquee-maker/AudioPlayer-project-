#pragma once

// ============================================================================
// RecommendationService — QObject-обёртка над RecommendationEngine.
//
// Слушает MusicLibrary::libraryChanged и ListeningStats::statsChanged,
// дебаунсит пересборку (по умолчанию 1500 мс) и отдаёт GUI готовые полки
// сигналом shelvesChanged(). Сеть в этом блоке не используется.
// ============================================================================

#include "recommend/RecommendationEngine.hpp"

#include <QObject>
#include <QTimer>

class MusicLibrary;
class ListeningStats;

class RecommendationService : public QObject {
    Q_OBJECT
public:
    RecommendationService(MusicLibrary& library, ListeningStats& stats,
                          QObject* parent = nullptr);
    ~RecommendationService() override = default;

    QList<RecommendationShelf> shelves() const;

    // Текущий трек исключается из рекомендаций (не рекомендуем то, что играет).
    void setCurrentTrack(const std::filesystem::path& path);

    // Внешние похожие исполнители из будущего блока D.
    void setExternalSimilarArtists(const QHash<QString, QStringList>& similar);

    // Для тестов и ручного обновления. 0 — пересобирать на следующем событии.
    void setDebounceInterval(int ms);
    int debounceInterval() const;

public slots:
    // Пересобрать немедленно, не дожидаясь дебаунса.
    void refresh();

signals:
    void shelvesChanged();

private:
    void scheduleRebuild();
    void rebuild();

    RecommendationEngine engine_;
    QTimer timer_;
    QList<RecommendationShelf> shelves_;
    int debounceMs_ = 1500;
};
