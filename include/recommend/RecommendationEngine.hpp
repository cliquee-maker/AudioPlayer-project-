#pragma once

// ============================================================================
// RecommendationEngine — локальный движок рекомендаций (блок B).
//
// Чистый вычислитель: без QObject, без сети и без записи в БД. На вход —
// библиотека и статистика прослушиваний, на выход — готовые полки. Это
// позволяет тестировать алгоритм на подставных данных и фиксированном seed.
//
// Формула и правила — TASKS_ALEXEY.md, B2/B3. Все компоненты нормализуются
// в 0..1, итог клампится; детерминированный jitter убирает «одинаковые»
// полки при равных score.
// ============================================================================

#include "recommend/RecommendationTypes.hpp"
#include "stats/ListeningStats.hpp"

#include <QHash>
#include <QStringList>

#include <cstdint>
#include <filesystem>
#include <vector>

class MusicLibrary;

class RecommendationEngine {
public:
    // 8–20 элементов на полку по ТЗ; 12 — компромисс для сетки GUI.
    static constexpr int kShelfLimit = 12;

    // Основной конструктор: берёт треки из библиотеки.
    RecommendationEngine(const MusicLibrary& library, const ListeningStats& stats);

    // Для тестов: явный список треков вместо MusicLibrary.
    RecommendationEngine(const std::vector<Track>& tracks, const ListeningStats& stats);

    // Строит полки. Пустые полки не возвращаются.
    QList<RecommendationShelf> build() const;

    // Карта «любимый артист -> похожие артисты» (появится в блоке D).
    // Пока используется как внешний boost, без него движок работает офлайн.
    void setExternalSimilarArtists(const QHash<QString, QStringList>& similar);

    // Трек, который играет сейчас: исключается из всех полок.
    void setCurrentTrack(const std::filesystem::path& path);

    // Seed детерминированного jitter. Одинаковый вход + seed = одинаковый
    // порядок; в тестах фиксируется, в приложении можно менять при refresh.
    void setSeed(quint32 seed);

private:
    const std::vector<Track>& tracks() const;

    const std::vector<Track>* tracks_ = nullptr;
    const ListeningStats& stats_;
    std::filesystem::path currentPath_;
    QHash<QString, QStringList> externalSimilar_;
    quint32 seed_ = 0;
};
