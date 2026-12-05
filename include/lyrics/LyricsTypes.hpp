#pragma once

// ============================================================================
// Типы слоя текстов песен (блок C).
//
// LyricsResult — единый ответ любого провайдера. Строки plain/synced могут
// быть пустыми: для инструментала и NotFound это нормально. Ошибки не
// кэшируются, поэтому error заполняется только при Status::Error.
// ============================================================================

#include "library/Track.hpp"

#include <QString>

struct LyricsResult {
    enum class Status { Ok, Instrumental, NotFound, Error };

    Status status = Status::Error;
    QString plain;
    QString synced;
    QString provider;          // "lrclib"
    qint64 providerId = 0;
    QString error;             // человекочитаемый текст для UI

    bool hasLyrics() const {
        return status == Status::Ok &&
               (!plain.isEmpty() || !synced.isEmpty());
    }
};

// Нормализация перед построением cache_key: регистр, пробелы, Unicode.
inline QString lyricsNormalize(const QString& value) {
    return value.normalized(QString::NormalizationForm_KC)
        .toLower()
        .trimmed()
        .simplified();
}

// Стабильный ключ кэша: artist + title + целые секунды длительности.
// Portishead / « portishead » / PORTISHEAD дают один и тот же ключ.
inline QString lyricsCacheKey(const Track& track) {
    const int durationSec = static_cast<int>(track.durationMs / 1000);
    return lyricsNormalize(track.artist) + QChar(0x1F) +
           lyricsNormalize(track.title) + QChar(0x1F) +
           QString::number(durationSec);
}

inline QString lyricsStatusToDb(LyricsResult::Status status) {
    switch (status) {
    case LyricsResult::Status::Ok: return QStringLiteral("ok");
    case LyricsResult::Status::Instrumental: return QStringLiteral("instrumental");
    case LyricsResult::Status::NotFound: return QStringLiteral("not_found");
    case LyricsResult::Status::Error: break;
    }
    return QStringLiteral("error");
}

inline LyricsResult::Status lyricsStatusFromDb(const QString& value) {
    if (value == QStringLiteral("ok")) return LyricsResult::Status::Ok;
    if (value == QStringLiteral("instrumental")) return LyricsResult::Status::Instrumental;
    if (value == QStringLiteral("not_found")) return LyricsResult::Status::NotFound;
    return LyricsResult::Status::Error;
}
