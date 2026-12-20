#include "gui/EqualizerDialog.hpp"

#include "audio/EqualizerOutput.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <iterator>
#include <QVBoxLayout>

#include <algorithm>

namespace {

struct Preset {
    const char* name;
    Equalizer::Curve curve;
};

// Предусиление компенсирует подъём полос. Единица соответствует 0,5 дБ.
constexpr Preset presets[] = {
    {"Стандартная", {}},
    {"Классика",       {-6,  4,  2,  0,  0, -2, -2,  0,  3,  2,  2}},
    {"Рок",           {-10,  8,  5, -2, -4, -1,  4,  6,  5,  3,  2}},
    {"Поп",            {-8, -2,  2,  4,  5,  5,  3,  0, -2, -2, -2}},
    {"Джаз",           {-8,  5,  3,  1,  2, -2, -1,  4,  4,  2,  1}},
    {"Хип-хоп",       {-12, 10,  7,  1, -3, -1,  3,  2,  3,  2,  1}},
    {"Клуб",          {-10,  6,  5,  4,  0, -1,  2,  6,  4,  2,  0}},
    {"Танцевальная",  {-12, 10,  5,  1, -3, -4,  1,  6,  5,  2,  1}},
    {"Техно",         {-12,  9,  4, -1, -4,  0,  5,  7,  5,  3,  2}},
    {"Регги",          {-9,  6,  6,  0, -4, -2,  3,  3,  0, -2, -3}},
    {"Бас",           {-12, 10,  7,  4,  1,  0,  0,  0,  0,  0,  0}},
    {"Бас и высокие", {-12,  9,  5,  0, -2, -4, -1,  4,  7,  3,  2}},
    {"Высокие частоты",{-9, -3, -2,  0,  0,  1,  3,  5,  6,  3,  2}},
    {"Вокал",          {-8, -6, -3, -1,  2,  5,  6,  1,  0, -1, -2}},
};
constexpr int manual = static_cast<int>(std::size(presets));

QVariantList encode(const Equalizer::Curve& curve) {
    QVariantList list;
    for (int value : curve) list.append(value);
    return list;
}

Equalizer::Curve decode(const QVariant& data) {
    Equalizer::Curve curve{};
    const auto list = data.toList();
    if (list.size() == static_cast<int>(curve.size())) {
        for (std::size_t i = 0; i < curve.size(); ++i)
            curve[i] = std::clamp(list.at(i).toInt(), -Equalizer::limit, Equalizer::limit);
    }
    return curve;
}

// Заливка от нулевой отметки показывает направление усиления.
class Fader : public QSlider {
public:
    explicit Fader(QWidget* parent) : QSlider(Qt::Vertical, parent) {
        setRange(-Equalizer::limit, Equalizer::limit);
        setPageStep(4);
        setMinimumSize(32, 180);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto accent = palette().highlight().color();
        auto ink = palette().windowText().color();
        const int x = width() / 2;
        const int mid = height() / 2;
        const int y = 10 + QStyle::sliderPositionFromValue(minimum(), maximum(), value(),
                                                         height() - 20, true);
        ink.setAlpha(42);
        p.setPen(QPen(ink, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(x, 10, x, height() - 10);
        for (int i = -2; i <= 2; ++i) {
            const int tick = mid + i * (height() - 20) / 4;
            ink.setAlpha(i == 0 ? 105 : 48);
            p.setPen(QPen(ink, 1));
            const int len = i == 0 ? 13 : 9;
            p.drawLine(x - len, tick, x - 6, tick);
            p.drawLine(x + 6, tick, x + len, tick);
        }
        p.setPen(QPen(accent, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(x, mid, x, y);
        p.setPen(Qt::NoPen);
        if (hasFocus() || underMouse()) {
            auto halo = accent;
            halo.setAlpha(54);
            p.setBrush(halo);
            p.drawRoundedRect(x - 15, y - 10, 30, 20, 7, 7);
        }
        p.setBrush(accent);
        p.drawRoundedRect(x - 11, y - 6, 22, 12, 4, 4);
        p.setPen(QPen(palette().highlightedText().color(), 1));
        p.drawLine(x - 5, y, x + 5, y);
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        setSliderDown(true);
        mouseMoveEvent(e);
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (isSliderDown())
            setValue(QStyle::sliderValueFromPosition(minimum(), maximum(),
                     qRound(e->position().y()) - 10, height() - 20, true));
    }

    void mouseReleaseEvent(QMouseEvent*) override { setSliderDown(false); }

    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) setValue(0);
    }
};
} // namespace

EqualizerDialog::EqualizerDialog(EqualizerOutput& output, QWidget* parent)
    : QDialog(parent), output_(output) {
    setObjectName(QStringLiteral("equalizerDialog"));
    resize(760, 404);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(18);
    auto* top = new QHBoxLayout;
    enabled_ = new QCheckBox(this);
    presets_ = new QComboBox(this);
    presets_->setMinimumWidth(170);
    presets_->setMaxVisibleItems(16);
    save_ = new QPushButton(this);
    remove_ = new QPushButton(this);
    reset_ = new QPushButton(this);
    for (auto* button : {save_, remove_, reset_}) button->setAutoDefault(false);
    top->addWidget(enabled_);
    top->addSpacing(12);
    top->addWidget(presets_, 1);
    top->addWidget(save_);
    top->addWidget(remove_);
    layout->addLayout(top);

    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(8);
    auto* line = new QFrame(this);
    line->setFrameShape(QFrame::VLine);
    line->setStyleSheet("color: rgba(130, 145, 165, 90);");
    grid->addWidget(line, 0, 1, 3, 1);
    for (std::size_t i = 0; i < sliders_.size(); ++i) {
        auto* slider = sliders_[i] = new Fader(this);
        slider->setObjectName(QStringLiteral("eqBand%1").arg(i));
        auto* label = new QLabel(this);
        if (i == 0) {
            preamp_ = label;
        } else {
            const int hz = Equalizer::frequencies[i - 1];
            label->setText(hz < 1000 ? QString::number(hz) : QString::number(hz / 1000) + "k");
        }
        auto* value = values_[i] = new QLabel(this);
        value->setMinimumWidth(fontMetrics().horizontalAdvance("+12.0") + 4);
        value->setAlignment(Qt::AlignCenter);
        const int col = i == 0 ? 0 : static_cast<int>(i + 1);
        grid->setColumnStretch(col, 1);
        grid->addWidget(label, 0, col, Qt::AlignCenter);
        grid->addWidget(slider, 1, col);
        grid->addWidget(value, 2, col);
        connect(slider, &QSlider::valueChanged, this, [this, i](int level) {
            curve_[i] = level;
            manualCurve_ = curve_;
            const QSignalBlocker block(presets_);
            presets_->setCurrentIndex(manual);
            refresh();
            apply();
        });
    }
    layout->addLayout(grid, 1);
    auto* bottom = new QHBoxLayout;
    hint_ = new QLabel(this);
    hint_->setWordWrap(true);
    bottom->addWidget(hint_, 1);
    bottom->addWidget(reset_);
    layout->addLayout(bottom);

    QSettings settings;
    settings.beginGroup("equalizer");
    const auto saved = settings.value("saved").toMap();
    for (auto it = saved.cbegin(); it != saved.cend(); ++it)
        saved_.insert(it.key(), decode(it.value()));
    for (int i = 0; i <= manual; ++i) presets_->addItem(QString());
    presets_->addItems(saved_.keys());
    curve_ = decode(settings.value("curve"));
    manualCurve_ = decode(settings.value("manual"));
    int index = manual;
    const auto name = settings.value("selected").toString();
    if (saved_.contains(name) && saved_.value(name) == curve_) {
        index = presets_->findText(name);
    } else if (!settings.value("editing", false).toBool()) {
        for (int i = 0; i < manual; ++i)
            if (curve_ == presets[i].curve) index = i;
    }
    presets_->setCurrentIndex(index);
    enabled_->setChecked(settings.value("enabled", false).toBool());
    retranslateUi();
    refresh();

    connect(enabled_, &QCheckBox::toggled, this, [this](bool on) {
        if (on) retranslateUi();
        apply();
    });
    connect(presets_, &QComboBox::activated, this, [this](int i) {
        if (i < 0) return;
        if (i < manual) curve_ = presets[i].curve;
        if (i == manual) curve_ = manualCurve_;
        if (i > manual) curve_ = saved_.value(presets_->currentText());
        refresh();
        apply();
    });
    connect(save_, &QPushButton::clicked, this, &EqualizerDialog::savePreset);
    connect(remove_, &QPushButton::clicked, this, &EqualizerDialog::deletePreset);
    connect(reset_, &QPushButton::clicked, this, [this] {
        curve_ = {};
        presets_->setCurrentIndex(0);
        refresh();
        apply();
    });
    connect(&output_, &EqualizerOutput::unavailable, this, [this] {
        enabled_->setChecked(false);
        hint_->setText(tr("Обработка недоступна. Проверьте устройство вывода и поддержку FFmpeg."));
    });
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    enabled_->setChecked(false);
    enabled_->setEnabled(false);
#endif
    output_.apply(enabled_->isChecked(), curve_);
}

void EqualizerDialog::apply() {
    QSettings settings;
    settings.beginGroup("equalizer");
    settings.setValue("enabled", enabled_->isChecked());
    settings.setValue("curve", encode(curve_));
    settings.setValue("editing", presets_->currentIndex() == manual);
    if (presets_->currentIndex() == manual) settings.setValue("manual", encode(manualCurve_));
    settings.setValue("selected", presets_->currentIndex() > manual ? presets_->currentText() : QString());
    output_.apply(enabled_->isChecked(), curve_);
}

void EqualizerDialog::refresh() {
    remove_->setEnabled(presets_->currentIndex() > manual);
    for (std::size_t i = 0; i < curve_.size(); ++i) {
        const QSignalBlocker block(sliders_[i]);
        sliders_[i]->setValue(curve_[i]);
        const auto db = QString::number(curve_[i] / 2.0, 'f', 1);
        values_[i]->setText(curve_[i] > 0 ? "+" + db : db);
    }
}

void EqualizerDialog::storePresets() const {
    QVariantMap data;
    for (auto it = saved_.cbegin(); it != saved_.cend(); ++it)
        data.insert(it.key(), encode(it.value()));
    QSettings().setValue("equalizer/saved", data);
}

void EqualizerDialog::savePreset() {
    const auto name = QInputDialog::getText(this, tr("Сохранить пресет"), tr("Название пресета")).trimmed();
    if (name.isEmpty()) return;
    if (presets_->findText(name, Qt::MatchFixedString) >= 0) {
        QMessageBox::information(this, tr("Эквалайзер"), tr("Такое название уже занято."));
        return;
    }
    saved_.insert(name, curve_);
    storePresets();
    presets_->addItem(name);
    presets_->setCurrentIndex(presets_->count() - 1);
    refresh();
    apply();
}

void EqualizerDialog::deletePreset() {
    if (presets_->currentIndex() <= manual) return;
    if (QMessageBox::question(this, tr("Эквалайзер"), tr("Удалить выбранный пресет?"))
        != QMessageBox::Yes) return;
    saved_.remove(presets_->currentText());
    storePresets();
    manualCurve_ = curve_;
    presets_->removeItem(presets_->currentIndex());
    presets_->setCurrentIndex(manual);
    refresh();
    apply();
}

void EqualizerDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) retranslateUi();
    QDialog::changeEvent(event);
}

void EqualizerDialog::retranslateUi() {
    setWindowTitle(tr("Эквалайзер"));
    enabled_->setText(tr("Включить эквалайзер"));
    presets_->setAccessibleName(tr("Пресет"));
    for (int i = 0; i < manual; ++i) presets_->setItemText(i, tr(presets[i].name));
    presets_->setItemText(manual, tr("Пользовательская"));
    save_->setText(tr("Сохранить…"));
    remove_->setText(tr("Удалить"));
    reset_->setText(tr("Сбросить"));
    preamp_->setText(tr("Предусиление"));
    sliders_[0]->setAccessibleName(preamp_->text());
    for (std::size_t i = 1; i < sliders_.size(); ++i)
        sliders_[i]->setAccessibleName(tr("%1 Гц").arg(Equalizer::frequencies[i - 1]));
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    hint_->setText(tr("Частота в Гц  ·  Усиление ±12 дБ  ·  Двойной щелчок сбрасывает полосу"));
#else
    hint_->setText(tr("Для обработки звука нужен Qt 6.8 или новее с FFmpeg."));
#endif
}
