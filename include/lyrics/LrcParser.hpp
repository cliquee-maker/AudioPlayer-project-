#pragma once

#include <QString>
#include <QVector>
#include <QtGlobal>

struct LrcLine {
    qint64 timeMs = 0;
    QString text;
};

// Парсит синхронизированный LRC-текст: поддерживает [mm:ss], [mm:ss.xx],
// [mm:ss.xxx], несколько таймкодов в одной строке и тег [offset:±ms].
QVector<LrcLine> parseLrc(const QString& syncedText);

// Возвращает индекс последней строки с timeMs <= positionMs,
// либо -1, если список пуст или позиция раньше первой строки.
int activeLrcLineIndex(const QVector<LrcLine>& lines, qint64 positionMs);
