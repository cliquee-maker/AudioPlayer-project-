#include "gui/GradientDialog.hpp"

#include "gui/ThemeManager.hpp"

#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QEvent>
#include <QGridLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

class GradientPreview : public QWidget {
public:
    explicit GradientPreview(QWidget* parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("gradientPreview"));
        setMinimumHeight(110);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setColors(const QColor& start, const QColor& end) {
        start_ = start;
        end_ = end;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QLinearGradient gradient(rect().topLeft(), rect().bottomRight());
        gradient.setColorAt(0.0, start_);
        gradient.setColorAt(1.0, end_);
        QPainterPath path;
        path.addRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 10.0, 10.0);
        painter.fillPath(path, gradient);
        painter.setPen(QPen(QColor(255, 255, 255, 60), 1.0));
        painter.drawPath(path);
    }

private:
    QColor start_;
    QColor end_;
};

namespace {

struct GradientPreset {
    const char* name;
    const char* start;
    const char* end;
};

const GradientPreset kPresets[] = {
    {"Ночь", "#0b101b", "#0d1522"},
    {"Закат", "#22103a", "#6b2d3c"},
    {"Океан", "#0b2545", "#134074"},
    {"Лес", "#10231b", "#234d32"},
};

constexpr int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));
constexpr int kCustomPresetIndex = kPresetCount;

QColor contrastingTextColor(const QColor& background) {
    return background.lightness() > 140 ? QColor(QStringLiteral("#0f172a"))
                                       : QColor(QStringLiteral("#f8fafc"));
}

}  // namespace

GradientDialog::GradientDialog(const QColor& start, const QColor& end, QWidget* parent)
    : QDialog(parent),
      startColor_(start.isValid() ? start : ThemeManager::defaultCustomGradientStart()),
      endColor_(end.isValid() ? end : ThemeManager::defaultCustomGradientEnd()) {
    setObjectName(QStringLiteral("gradientDialog"));
    setModal(true);

    preview_ = new GradientPreview(this);

    startLabel_ = new QLabel(this);
    endLabel_ = new QLabel(this);
    presetLabel_ = new QLabel(this);

    startButton_ = new QPushButton(this);
    startButton_->setObjectName(QStringLiteral("gradientStartButton"));
    startButton_->setCursor(Qt::PointingHandCursor);
    connect(startButton_, &QPushButton::clicked, this, [this] { chooseColor(true); });

    endButton_ = new QPushButton(this);
    endButton_->setObjectName(QStringLiteral("gradientEndButton"));
    endButton_->setCursor(Qt::PointingHandCursor);
    connect(endButton_, &QPushButton::clicked, this, [this] { chooseColor(false); });

    presetCombo_ = new QComboBox(this);
    presetCombo_->setObjectName(QStringLiteral("gradientPresetCombo"));
    for (int i = 0; i < kPresetCount; ++i) {
        presetCombo_->addItem(QString());
    }
    presetCombo_->addItem(QString());
    connect(presetCombo_, &QComboBox::currentIndexChanged, this,
            &GradientDialog::applyPreset);

    auto* form = new QGridLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    form->addWidget(startLabel_, 0, 0);
    form->addWidget(startButton_, 0, 1);
    form->addWidget(endLabel_, 1, 0);
    form->addWidget(endButton_, 1, 1);
    form->addWidget(presetLabel_, 2, 0);
    form->addWidget(presetCombo_, 2, 1);
    form->setColumnStretch(1, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         this);
    buttons->setObjectName(QStringLiteral("gradientDialogButtons"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);
    layout->addWidget(preview_);
    layout->addLayout(form);
    layout->addWidget(buttons);

    retranslateUi();
    refreshUi();
}

QColor GradientDialog::gradientStart() const {
    return startColor_;
}

QColor GradientDialog::gradientEnd() const {
    return endColor_;
}

void GradientDialog::setGradientColors(const QColor& start, const QColor& end) {
    if (start.isValid()) startColor_ = start;
    if (end.isValid()) endColor_ = end;
    refreshUi();
}

void GradientDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
    QDialog::changeEvent(event);
}

void GradientDialog::chooseColor(bool start) {
    const QColor current = start ? startColor_ : endColor_;
    const QString title = start ? tr("Начальный цвет") : tr("Конечный цвет");
    const QColor chosen = QColorDialog::getColor(current, this, title);
    if (!chosen.isValid()) return;
    if (start) {
        startColor_ = chosen;
    } else {
        endColor_ = chosen;
    }
    refreshUi();
}

void GradientDialog::applyPreset(int index) {
    if (index < 0 || index >= kPresetCount) return;
    startColor_ = QColor(QString::fromLatin1(kPresets[index].start));
    endColor_ = QColor(QString::fromLatin1(kPresets[index].end));
    refreshUi();
}

void GradientDialog::refreshUi() {
    const auto styleSwatch = [](QPushButton* button, const QColor& color) {
        const QColor text = contrastingTextColor(color);
        button->setText(color.name(QColor::HexRgb).toUpper());
        button->setStyleSheet(
            QStringLiteral("QPushButton { background-color: %1; color: %2; "
                           "border: 1px solid rgba(128, 128, 128, 150); "
                           "border-radius: 8px; padding: 6px 12px; font-weight: 600; }")
                .arg(color.name(QColor::HexRgb), text.name(QColor::HexRgb)));
    };
    styleSwatch(startButton_, startColor_);
    styleSwatch(endButton_, endColor_);
    preview_->setColors(startColor_, endColor_);

    int presetIndex = kCustomPresetIndex;
    for (int i = 0; i < kPresetCount; ++i) {
        if (startColor_ == QColor(QString::fromLatin1(kPresets[i].start)) &&
            endColor_ == QColor(QString::fromLatin1(kPresets[i].end))) {
            presetIndex = i;
            break;
        }
    }
    const QSignalBlocker blocker(presetCombo_);
    presetCombo_->setCurrentIndex(presetIndex);
}

void GradientDialog::retranslateUi() {
    setWindowTitle(tr("Свой градиент"));
    startLabel_->setText(tr("Начальный цвет"));
    endLabel_->setText(tr("Конечный цвет"));
    startButton_->setToolTip(tr("Начальный цвет"));
    endButton_->setToolTip(tr("Конечный цвет"));
    presetLabel_->setText(tr("Пресет"));
    presetCombo_->setToolTip(tr("Пресет градиента"));

    for (int i = 0; i < kPresetCount; ++i) {
        presetCombo_->setItemText(i, tr(kPresets[i].name));
    }
    presetCombo_->setItemText(kCustomPresetIndex, tr("Свой вариант"));
}
