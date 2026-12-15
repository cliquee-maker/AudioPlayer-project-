#include "gui/ClickableSlider.hpp"

#include <QMouseEvent>
#include <QStyle>
#include <QStyleOptionSlider>

#include <algorithm>

ClickableSlider::ClickableSlider(Qt::Orientation orientation, QWidget* parent)
    : QSlider(orientation, parent) {}

void ClickableSlider::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && maximum() > minimum()) {
        QStyleOptionSlider option;
        initStyleOption(&option);

        const QRect handleRect = style()->subControlRect(
            QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        const QPoint pos = event->position().toPoint();

        // Клик мимо ручки: сразу переносим значение в точку нажатия.
        if (!handleRect.contains(pos)) {
            const QRect grooveRect = style()->subControlRect(
                QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
            const QRect trackRect =
                grooveRect.isValid() && grooveRect.width() > 0 ? grooveRect : rect();
            const int span = orientation() == Qt::Horizontal ? trackRect.width()
                                                             : trackRect.height();
            const int offset = orientation() == Qt::Horizontal
                                   ? pos.x() - trackRect.x()
                                   : pos.y() - trackRect.y();
            const int value = QStyle::sliderValueFromPosition(
                minimum(), maximum(), std::clamp(offset, 0, std::max(0, span)), span,
                option.upsideDown);
            setValue(value);
            emit clickedValue(value);
            event->accept();
            return;
        }
    }
    QSlider::mousePressEvent(event);
}
