#pragma once

#include "audio/Equalizer.hpp"

#include <QDialog>
#include <QMap>

class EqualizerOutput;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;

class EqualizerDialog : public QDialog {
    Q_OBJECT
public:
    explicit EqualizerDialog(EqualizerOutput& output, QWidget* parent = nullptr);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refresh();
    void apply();
    void storePresets() const;
    void savePreset();
    void deletePreset();
    void retranslateUi();

    EqualizerOutput& output_;
    Equalizer::Curve curve_{}, manualCurve_{};
    QMap<QString, Equalizer::Curve> saved_;
    QComboBox* presets_;
    QCheckBox* enabled_;
    QPushButton* save_;
    QPushButton* remove_;
    QPushButton* reset_;
    QLabel* preamp_;
    QLabel* hint_;
    std::array<QSlider*, Equalizer::frequencies.size() + 1> sliders_{};
    std::array<QLabel*, Equalizer::frequencies.size() + 1> values_{};
};
