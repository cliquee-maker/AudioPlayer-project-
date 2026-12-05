#pragma once

// ============================================================================
// Типы рекомендаций — общие для движка, сервиса и GUI.
// Элемент полки — конкретный трек из локальной библиотеки, который можно
// сразу поставить в плейлист. source оставлен для будущих внешних источников
// (MusicBrainz/ListenBrainz, блок D): local | musicbrainz | listenbrainz.
// ============================================================================

#include "library/Track.hpp"

#include <QList>
#include <QString>

struct RecommendationItem {
    Track track;                 // полный трек для запуска из GUI
    double score = 0.0;          // 0..1, для сортировки
    QString reason;              // «Похоже на Portishead»
    QString source = QStringLiteral("local");
};

struct RecommendationShelf {
    QString id;                  // similar | genres | evening | new | discovery
    QString title;               // «Похоже на любимое»
    QString subtitle;
    QList<RecommendationItem> items;
};
