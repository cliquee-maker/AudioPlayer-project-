#pragma once

#include <QColor>
#include <QDialog>

class QComboBox;
class QEvent;
class QLabel;
class QPushButton;
class GradientPreview;

class GradientDialog : public QDialog {
    Q_OBJECT
public:
    explicit GradientDialog(const QColor& start, const QColor& end,
                            QWidget* parent = nullptr);

    QColor gradientStart() const;
    QColor gradientEnd() const;
    void setGradientColors(const QColor& start, const QColor& end);

protected:
    void changeEvent(QEvent* event) override;

private:
    void chooseColor(bool start);
    void applyPreset(int index);
    void refreshUi();
    void retranslateUi();

    QColor startColor_;
    QColor endColor_;
    GradientPreview* preview_ = nullptr;
    QLabel* startLabel_ = nullptr;
    QLabel* endLabel_ = nullptr;
    QLabel* presetLabel_ = nullptr;
    QPushButton* startButton_ = nullptr;
    QPushButton* endButton_ = nullptr;
    QComboBox* presetCombo_ = nullptr;
};
