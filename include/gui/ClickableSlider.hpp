#pragma once

#include <QSlider>

// Горизонтальный ползунок, который переходит в точку клика по дорожке.
// Перетаскивание за ручку по-прежнему работает штатными средствами QSlider.
class ClickableSlider : public QSlider {
    Q_OBJECT
public:
    explicit ClickableSlider(Qt::Orientation orientation, QWidget* parent = nullptr);

signals:
    void clickedValue(int value);

protected:
    void mousePressEvent(QMouseEvent* event) override;
};
