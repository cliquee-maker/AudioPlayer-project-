#pragma once

#include <QColor>
#include <QIcon>

class QPalette;

enum class TransportIcon {
    Play,
    Pause,
    Stop,
    Previous,
    Next,
    Shuffle,
    Repeat,
    RepeatOne,
    Effect,
    Volume,
    VolumeMuted,
};

// Монохромная иконка транспорта, нарисованная векторно (без Unicode-глифов,
// которые выглядят по-разному в зависимости от шрифта).
QIcon makeTransportIcon(TransportIcon icon, const QColor& color,
                        const QColor& checkedColor = QColor());

// Цвет иконки на круглой кнопке play/pause: тёмный на белом круге
// (тёмная/адаптивная темы), белый на синей кнопке светлой темы.
QColor transportPlayIconColor(const QPalette& palette);
