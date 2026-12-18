#pragma once

// ============================================================================
// Ручная коррекция синхронизации текста (LRC).
//
// Положительное смещение сдвигает показ строк раньше по времени (текст
// «успевает»), отрицательное — позже. Значение хранится в QSettings, мс.
// ============================================================================

#include <QSettings>
#include <QString>

#include <algorithm>

namespace lyrics_sync {

inline constexpr int kMinOffsetMs = -10'000;
inline constexpr int kMaxOffsetMs = 10'000;
inline constexpr int kStepMs = 500;

inline int clampOffsetMs(int offsetMs) {
    return std::clamp(offsetMs, kMinOffsetMs, kMaxOffsetMs);
}

inline int loadOffsetMs() {
    const int stored =
        QSettings().value(QStringLiteral("lyrics/syncOffsetMs"), 0).toInt();
    return clampOffsetMs(stored);
}

inline void saveOffsetMs(int offsetMs) {
    QSettings().setValue(QStringLiteral("lyrics/syncOffsetMs"),
                         clampOffsetMs(offsetMs));
}

}  // namespace lyrics_sync
