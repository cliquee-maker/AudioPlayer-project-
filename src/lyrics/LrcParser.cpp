#include "lyrics/LrcParser.hpp"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>

namespace {

qint64 parseFractionalMs(const QString& frac) {
    if (frac.isEmpty()) return 0;
    const qint64 value = frac.toLongLong();
    if (frac.size() == 1) return value * 100;
    if (frac.size() == 2) return value * 10;
    return value;
}

}  // namespace

QVector<LrcLine> parseLrc(const QString& syncedText) {
    QVector<LrcLine> lines;
    if (syncedText.trimmed().isEmpty()) return lines;

    static const QRegularExpression offsetRe(
        QStringLiteral(R"(^\s*\[offset\s*:\s*([+-]?\d+)\s*\]\s*$)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tagRe(
        QStringLiteral(R"(^\[(\d{1,3}):(\d{2})(?:[.:](\d{1,3}))?\])"));

    qint64 offsetMs = 0;
    struct RawEntry {
        qint64 rawMs = 0;
        QString text;
    };
    QVector<RawEntry> rawEntries;

    const QStringList rawLines = syncedText.split(QLatin1Char('\n'));
    for (QString line : rawLines) {
        if (line.endsWith(QLatin1Char('\r'))) line.chop(1);
        const QString trimmedLine = line.trimmed();
        if (trimmedLine.isEmpty()) continue;

        const QRegularExpressionMatch offsetMatch = offsetRe.match(trimmedLine);
        if (offsetMatch.hasMatch()) {
            offsetMs = offsetMatch.captured(1).toLongLong();
            continue;
        }

        QVector<qint64> timestamps;
        int pos = 0;
        while (pos < trimmedLine.size()) {
            while (pos < trimmedLine.size() && trimmedLine.at(pos).isSpace()) ++pos;
            const QRegularExpressionMatch m = tagRe.match(trimmedLine.mid(pos));
            if (!m.hasMatch()) break;

            const qint64 minutes = m.captured(1).toLongLong();
            const qint64 seconds = m.captured(2).toLongLong();
            if (seconds < 60) {
                const qint64 fracMs = parseFractionalMs(m.captured(3));
                timestamps.append((minutes * 60 + seconds) * 1000 + fracMs);
            }
            pos += m.capturedLength();
        }

        if (timestamps.isEmpty()) continue;
        const QString lyricText = trimmedLine.mid(pos).trimmed();
        if (lyricText.isEmpty()) continue;

        for (qint64 ts : timestamps) {
            rawEntries.append({ts, lyricText});
        }
    }

    lines.reserve(rawEntries.size());
    for (const RawEntry& entry : rawEntries) {
        const qint64 adjusted = std::max<qint64>(0, entry.rawMs - offsetMs);
        lines.append({adjusted, entry.text});
    }

    std::stable_sort(lines.begin(), lines.end(),
                     [](const LrcLine& a, const LrcLine& b) {
                         return a.timeMs < b.timeMs;
                     });
    return lines;
}

int activeLrcLineIndex(const QVector<LrcLine>& lines, qint64 positionMs) {
    if (lines.isEmpty() || positionMs < lines.first().timeMs) return -1;

    const auto it = std::upper_bound(
        lines.begin(), lines.end(), positionMs,
        [](qint64 pos, const LrcLine& line) { return pos < line.timeMs; });
    return static_cast<int>(it - lines.begin()) - 1;
}
