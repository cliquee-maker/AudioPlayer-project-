#include "gui/TransportIcons.hpp"

#include "gui/ThemeManager.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QPolygonF>

#include <cmath>

namespace {

constexpr int kCanvas = 24;
constexpr int kPixmapSize = 64;

void drawIcon(QPainter& painter, TransportIcon icon, const QColor& color) {
    QPen pen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    switch (icon) {
    case TransportIcon::Play: {
        QPolygonF triangle;
        triangle << QPointF(8.2, 5.2) << QPointF(19.0, 12.0) << QPointF(8.2, 18.8);
        painter.setPen(QPen(color, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(color);
        painter.drawPolygon(triangle);
        break;
    }
    case TransportIcon::Pause:
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(7.0, 5.2, 3.5, 13.6), 1.4, 1.4);
        painter.drawRoundedRect(QRectF(13.5, 5.2, 3.5, 13.6), 1.4, 1.4);
        break;
    case TransportIcon::Stop:
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(6.2, 6.2, 11.6, 11.6), 2.2, 2.2);
        break;
    case TransportIcon::Previous: {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(5.2, 5.8, 2.4, 12.4), 1.1, 1.1);
        QPolygonF triangle;
        triangle << QPointF(18.6, 5.8) << QPointF(18.6, 18.2) << QPointF(9.0, 12.0);
        painter.setPen(QPen(color, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolygon(triangle);
        break;
    }
    case TransportIcon::Next: {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(16.4, 5.8, 2.4, 12.4), 1.1, 1.1);
        QPolygonF triangle;
        triangle << QPointF(5.4, 5.8) << QPointF(5.4, 18.2) << QPointF(15.0, 12.0);
        painter.setPen(QPen(color, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolygon(triangle);
        break;
    }
    case TransportIcon::Shuffle: {
        QPainterPath upper;
        upper.moveTo(3.8, 7.2);
        upper.cubicTo(9.0, 7.2, 9.6, 16.8, 15.0, 16.8);
        upper.lineTo(18.2, 16.8);
        QPainterPath upperHead;
        upperHead.moveTo(15.6, 14.2);
        upperHead.lineTo(18.4, 16.8);
        upperHead.lineTo(15.6, 19.4);
        painter.drawPath(upper);
        painter.drawPath(upperHead);

        QPainterPath lower;
        lower.moveTo(3.8, 16.8);
        lower.cubicTo(9.0, 16.8, 9.6, 7.2, 15.0, 7.2);
        lower.lineTo(18.2, 7.2);
        QPainterPath lowerHead;
        lowerHead.moveTo(15.6, 4.6);
        lowerHead.lineTo(18.4, 7.2);
        lowerHead.lineTo(15.6, 9.8);
        painter.drawPath(lower);
        painter.drawPath(lowerHead);
        break;
    }
    case TransportIcon::Repeat:
    case TransportIcon::RepeatOne: {
        QPainterPath top;
        top.moveTo(4.6, 9.0);
        top.lineTo(17.4, 9.0);
        top.moveTo(14.8, 6.2);
        top.lineTo(17.6, 9.0);
        top.lineTo(14.8, 11.8);
        painter.drawPath(top);

        QPainterPath bottom;
        bottom.moveTo(19.4, 15.0);
        bottom.lineTo(6.6, 15.0);
        bottom.moveTo(9.2, 12.2);
        bottom.lineTo(6.4, 15.0);
        bottom.lineTo(9.2, 17.8);
        painter.drawPath(bottom);

        if (icon == TransportIcon::RepeatOne) {
            QPainterPath one;
            one.moveTo(10.9, 11.4);
            one.lineTo(12.4, 10.4);
            one.lineTo(12.4, 13.6);
            painter.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(one);
        }
        break;
    }
    case TransportIcon::Effect: {
        QPainterPath star;
        const QPointF center(12.0, 12.0);
        const qreal outer = 8.2;
        const qreal inner = 2.6;
        for (int i = 0; i < 8; ++i) {
            const qreal angle = -1.5707963267948966 + i * 0.7853981633974483;
            const qreal radius = (i % 2 == 0) ? outer : inner;
            const QPointF point(center.x() + radius * std::cos(angle),
                                center.y() + radius * std::sin(angle));
            if (i == 0) {
                star.moveTo(point);
            } else {
                star.lineTo(point);
            }
        }
        star.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(star);
        break;
    }
    case TransportIcon::Volume:
    case TransportIcon::VolumeMuted: {
        QPainterPath body;
        body.moveTo(4.0, 9.4);
        body.lineTo(7.6, 9.4);
        body.lineTo(11.4, 6.0);
        body.lineTo(11.4, 18.0);
        body.lineTo(7.6, 14.6);
        body.lineTo(4.0, 14.6);
        body.closeSubpath();
        painter.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(body);

        if (icon == TransportIcon::VolumeMuted) {
            painter.drawLine(QPointF(14.8, 9.8), QPointF(19.4, 14.2));
            painter.drawLine(QPointF(19.4, 9.8), QPointF(14.8, 14.2));
        } else {
            QPainterPath innerWave;
            innerWave.moveTo(14.0, 9.4);
            innerWave.quadTo(16.2, 12.0, 14.0, 14.6);
            painter.drawPath(innerWave);
            QPainterPath outerWave;
            outerWave.moveTo(16.8, 7.2);
            outerWave.quadTo(20.6, 12.0, 16.8, 16.8);
            painter.drawPath(outerWave);
        }
        break;
    }
    }
}

QPixmap renderIcon(TransportIcon icon, const QColor& color) {
    QPixmap pixmap(kPixmapSize, kPixmapSize);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(kPixmapSize / static_cast<qreal>(kCanvas),
                  kPixmapSize / static_cast<qreal>(kCanvas));
    drawIcon(painter, icon, color);
    return pixmap;
}

QColor withAlpha(QColor color, int alpha) {
    color.setAlpha(alpha);
    return color;
}

}  // namespace

QIcon makeTransportIcon(TransportIcon icon, const QColor& color,
                        const QColor& checkedColor) {
    QIcon result;
    const bool plain = !checkedColor.isValid();
    const QColor checked = plain ? color : checkedColor;

    result.addPixmap(renderIcon(icon, plain ? color : withAlpha(color, 200)),
                     QIcon::Normal, QIcon::Off);
    result.addPixmap(renderIcon(icon, withAlpha(color, 255)), QIcon::Active, QIcon::Off);
    result.addPixmap(renderIcon(icon, withAlpha(color, 70)), QIcon::Disabled, QIcon::Off);
    result.addPixmap(renderIcon(icon, withAlpha(checked, 255)), QIcon::Normal, QIcon::On);
    result.addPixmap(renderIcon(icon, withAlpha(checked, 255)), QIcon::Active, QIcon::On);
    result.addPixmap(renderIcon(icon, withAlpha(checked, 70)), QIcon::Disabled, QIcon::On);
    return result;
}

QColor transportPlayIconColor(const QPalette& palette) {
    const QString theme = ThemeManager::currentTheme();
    if (theme == QStringLiteral("dark") || theme == QStringLiteral("adaptive")) {
        return QColor(QStringLiteral("#0f172a"));
    }
    if (theme == QStringLiteral("light")) {
        return QColor(QStringLiteral("#ffffff"));
    }
    if (theme == QStringLiteral("custom")) {
        const int averageLightness =
            (ThemeManager::customGradientStart().lightness() +
             ThemeManager::customGradientEnd().lightness()) / 2;
        return averageLightness > 140 ? QColor(QStringLiteral("#ffffff"))
                                      : QColor(QStringLiteral("#0f172a"));
    }
    return palette.color(QPalette::ButtonText);
}
