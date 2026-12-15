#pragma once

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QRect>
#include <QSize>
#include <QVector>

class QPainter;

class AdaptiveBackdrop {
public:
    explicit AdaptiveBackdrop(bool vibrant = false, bool animateMotion = false);

    void setImage(const QImage& image, bool animate);
    bool tick(qreal dtSeconds, bool playing, bool animateMotion);
    bool isTransitioning() const;
    void paint(QPainter& painter, const QRect& widgetRect, const QRect& dirtyRect) const;

    static QVector<QColor> extractColors(const QImage& image, bool vibrant = false);

private:
    QImage currentBlendedTexture() const;
    void composeFrame(bool animateMotion) const;

    bool vibrant_ = false;
    bool animateMotion_ = false;
    qreal phase_ = 0.0;
    qreal blend_ = 1.0;
    QImage fromTexture_;
    QImage targetTexture_;
    mutable QImage frameBuffer_;
    mutable QPixmap cachedPixmap_;
    mutable QSize cachedSize_;
    mutable bool cacheDirty_ = true;
};
