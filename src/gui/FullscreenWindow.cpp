#include "gui/FullscreenWindow.hpp"

#include "audio/AudioEngine.hpp"
#include "library/Playlist.hpp"
#include "library/Track.hpp"

#include <QAbstractItemView>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QEasingCurve>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSettings>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpacerItem>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {

constexpr int kPaddingX = 8;
constexpr int kPaddingY = 12;
constexpr int kLyricFontPx = 26;

QString formatMs(qint64 ms) {
    const qint64 clamped = std::max<qint64>(0, ms);
    const qint64 total = clamped / 1000;
    return QStringLiteral("%1:%2")
        .arg(total / 60, 2, 10, QLatin1Char('0'))
        .arg(total % 60, 2, 10, QLatin1Char('0'));
}

std::array<QColor, 5> fallbackPalette() {
    return {
        QColor(48, 62, 128),
        QColor(92, 54, 134),
        QColor(34, 84, 118),
        QColor(112, 60, 112),
        QColor(38, 52, 92),
    };
}

QColor normalizeOrbColor(const QColor& raw, bool preserveLowSaturation) {
    float h = 0.0f;
    float s = 0.0f;
    float v = 0.0f;
    raw.getHsvF(&h, &s, &v);
    if (h < 0.0f) h = 0.62f;
    const float targetS = preserveLowSaturation ? std::clamp(s, 0.05f, 0.35f)
                                                : std::clamp(s, 0.45f, 0.88f);
    const float targetV = std::clamp(v, 0.36f, 0.76f);
    return QColor::fromHsvF(h, targetS, targetV);
}

QColor lerpColor(const QColor& a, const QColor& b, qreal t) {
    const qreal k = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(
        a.redF() + (b.redF() - a.redF()) * k,
        a.greenF() + (b.greenF() - a.greenF()) * k,
        a.blueF() + (b.blueF() - a.blueF()) * k,
        a.alphaF() + (b.alphaF() - a.alphaF()) * k);
}

QImage buildBlurredBackdrop(const QImage& image) {
    if (image.isNull()) return {};
    const QImage tiny = image.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return tiny.scaled(48, 48, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

class FullscreenLyricsDelegate : public QStyledItemDelegate {
public:
    explicit FullscreenLyricsDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        painter->save();
        painter->setRenderHint(QPainter::TextAntialiasing, true);

        const QString text = index.data(Qt::DisplayRole).toString();
        const bool active = index.data(Qt::UserRole + 1).toBool();
        const bool hovered = (option.state & QStyle::State_MouseOver) != 0;

        int viewportHeight = option.widget ? option.widget->height() : 0;
        if (const auto* view = qobject_cast<const QAbstractItemView*>(option.widget)) {
            if (view->viewport() != nullptr) viewportHeight = view->viewport()->height();
        }

        qreal edgeFactor = 1.0;
        if (viewportHeight > 0) {
            const qreal centerY = option.rect.center().y();
            const qreal fadeZone = std::max<qreal>(1.0, viewportHeight * 0.16);
            if (centerY < fadeZone) {
                edgeFactor = std::clamp(centerY / fadeZone, 0.18, 1.0);
            } else if (centerY > viewportHeight - fadeZone) {
                edgeFactor = std::clamp((viewportHeight - centerY) / fadeZone, 0.18, 1.0);
            }
        }

        const int baseAlpha = active ? 250 : (hovered ? 190 : 115);
        QColor color(255, 255, 255, qRound(baseAlpha * edgeFactor));

        QFont font = option.font;
        font.setPixelSize(kLyricFontPx);
        font.setBold(true);
        painter->setFont(font);
        painter->setPen(color);

        const QRect textRect = option.rect.adjusted(kPaddingX, kPaddingY, -kPaddingX, -kPaddingY);
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, text);
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override {
        int width = option.rect.width();
        if (const auto* view = qobject_cast<const QAbstractItemView*>(option.widget)) {
            if (view->viewport() != nullptr && view->viewport()->width() > 0) {
                width = view->viewport()->width();
            }
        }
        if (width <= 0) width = 460;

        QFont font = option.font;
        font.setPixelSize(kLyricFontPx);
        font.setBold(true);
        const QFontMetrics fm(font);
        const int innerWidth = std::max(80, width - kPaddingX * 2);
        const QRect bounds = fm.boundingRect(QRect(0, 0, innerWidth, 4000),
                                             Qt::AlignLeft | Qt::TextWordWrap,
                                             index.data(Qt::DisplayRole).toString());
        return QSize(width, bounds.height() + kPaddingY * 2);
    }
};

}  // namespace

class FullscreenCoverWidget : public QWidget {
public:
    explicit FullscreenCoverWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setTargetSize(280);
    }

    void setCover(const QPixmap& cover) {
        cover_ = cover;
        update();
    }

    void clearCover() {
        cover_ = QPixmap();
        update();
    }

    void setTargetSize(int side) {
        const int clamped = std::max(140, side);
        if (side_ == clamped) return;
        side_ = clamped;
        setFixedSize(side_, side_);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

        constexpr qreal kMargin = 14.0;
        constexpr qreal kRadius = 12.0;
        const qreal boxSide = std::max<qreal>(40.0, std::min(width(), height()) - kMargin * 2.0);
        const QRectF target((width() - boxSide) / 2.0, (height() - boxSide) / 2.0 - 2.0,
                            boxSide, boxSide);

        for (int step = 5; step >= 1; --step) {
            const qreal spread = step * 2.4;
            const QRectF shadowRect = target.adjusted(-spread, -spread + 4.0,
                                                      spread, spread + 6.0);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, 26 - step * 3));
            painter.drawRoundedRect(shadowRect, kRadius + spread * 0.4, kRadius + spread * 0.4);
        }

        QPainterPath clip;
        clip.addRoundedRect(target, kRadius, kRadius);

        if (!cover_.isNull()) {
            painter.save();
            painter.setClipPath(clip);
            const qreal srcSide = std::min(cover_.width(), cover_.height());
            const QRectF source((cover_.width() - srcSide) / 2.0,
                                (cover_.height() - srcSide) / 2.0,
                                srcSide, srcSide);
            painter.drawPixmap(target, cover_, source);
            painter.restore();

            painter.setPen(QPen(QColor(255, 255, 255, 28), 1.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(target, kRadius, kRadius);
            return;
        }

        painter.setPen(QPen(QColor(255, 255, 255, 42), 1.0));
        painter.setBrush(QColor(255, 255, 255, 18));
        painter.drawRoundedRect(target, kRadius, kRadius);

        QFont font = painter.font();
        font.setPixelSize(std::max(36, qRound(boxSide * 0.30)));
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(QColor(255, 255, 255, 170));
        painter.drawText(target, Qt::AlignCenter, QStringLiteral("♪"));
    }

private:
    QPixmap cover_;
    int side_ = 280;
};

FullscreenWindow::FullscreenWindow(AudioEngine& engine, Playlist& playlist,
                                   QWidget* parent)
    : QWidget(parent),
      engine_(engine),
      playlist_(playlist) {
    setObjectName(QStringLiteral("fullscreenPlayerWindow"));
    setWindowTitle(QStringLiteral("LOCAL AUDIO PLAYER"));
    setFocusPolicy(Qt::StrongFocus);

    const auto defaults = fallbackPalette();
    fromPalette_ = defaults;
    targetPalette_ = defaults;
    currentPalette_ = defaults;

    lyricsVisible_ =
        QSettings().value(QStringLiteral("fullscreen/showLyrics"), true).toBool();

    setupUi();
    setupConnections();
    applyStyleSheet();

    bgTimer_ = new QTimer(this);
    bgTimer_->setInterval(33);
    connect(bgTimer_, &QTimer::timeout, this, &FullscreenWindow::tickBackground);

    retranslateUi();
    refreshTrack();
    refreshPlaybackState(engine_.isPlaying());
    refreshTime(engine_.positionMs());
    refreshRepeatButton();
    refreshVolumeUi(qRound(engine_.volume()));
    applyLyricsVisibility();
}

QVector<QColor> FullscreenWindow::extractAdaptiveColors(const QImage& image) {
    const auto defaults = fallbackPalette();
    if (image.isNull()) {
        return QVector<QColor>(defaults.begin(), defaults.end());
    }

    const QImage sampled = image.convertToFormat(QImage::Format_ARGB32)
                               .scaled(24, 24, Qt::IgnoreAspectRatio,
                                       Qt::SmoothTransformation);

    struct Bin {
        double weight = 0.0;
        double sumR = 0.0;
        double sumG = 0.0;
        double sumB = 0.0;
    };
    constexpr int kHueBins = 12;
    std::array<Bin, kHueBins + 1> bins{};
    double totalR = 0.0;
    double totalG = 0.0;
    double totalB = 0.0;
    double totalWeight = 0.0;

    for (int y = 0; y < sampled.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(sampled.constScanLine(y));
        for (int x = 0; x < sampled.width(); ++x) {
            const QColor c = QColor::fromRgba(row[x]);
            if (c.alpha() < 32) continue;

            float h = 0.0f;
            float s = 0.0f;
            float v = 0.0f;
            c.getHsvF(&h, &s, &v);

            const double weight = (0.25 + static_cast<double>(s)) *
                                  (0.25 + static_cast<double>(v));
            totalR += c.redF() * weight;
            totalG += c.greenF() * weight;
            totalB += c.blueF() * weight;
            totalWeight += weight;

            // Skip extreme near-black / near-white pixels for chromatic buckets.
            if (v < 0.08f || (v > 0.96f && s < 0.08f)) continue;

            const int binIndex = (s < 0.14f || h < 0.0f)
                ? kHueBins
                : std::clamp(static_cast<int>(h * kHueBins), 0, kHueBins - 1);
            Bin& bin = bins[static_cast<std::size_t>(binIndex)];
            bin.weight += weight;
            bin.sumR += c.redF() * weight;
            bin.sumG += c.greenF() * weight;
            bin.sumB += c.blueF() * weight;
        }
    }

    struct Candidate {
        int binIndex = 0;
        double weight = 0.0;
        QColor color;
    };
    QVector<Candidate> candidates;
    for (int i = 0; i < kHueBins; ++i) {
        const Bin& b = bins[static_cast<std::size_t>(i)];
        if (b.weight <= 0.0) continue;
        const QColor avg = QColor::fromRgbF(b.sumR / b.weight,
                                            b.sumG / b.weight,
                                            b.sumB / b.weight);
        candidates.push_back({i, b.weight, normalizeOrbColor(avg, false)});
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) {
                  return a.weight > b.weight;
              });

    QVector<QColor> result;
    result.reserve(5);
    for (const Candidate& cand : candidates) {
        result.push_back(cand.color);
        if (result.size() == 5) break;
    }

    if (result.isEmpty()) {
        QColor base;
        if (totalWeight > 0.0) {
            base = QColor::fromRgbF(totalR / totalWeight,
                                    totalG / totalWeight,
                                    totalB / totalWeight);
        } else if (bins[kHueBins].weight > 0.0) {
            const Bin& nb = bins[kHueBins];
            base = QColor::fromRgbF(nb.sumR / nb.weight,
                                    nb.sumG / nb.weight,
                                    nb.sumB / nb.weight);
        } else {
            return QVector<QColor>(defaults.begin(), defaults.end());
        }
        result.push_back(normalizeOrbColor(base, true));
    }

    // Fill up to 5 orbs with harmonious shifted/tinted variants of the dominant hue.
    const QColor anchor = result.first();
    float anchorH = 0.0f;
    float anchorS = 0.0f;
    float anchorV = 0.0f;
    anchor.getHsvF(&anchorH, &anchorS, &anchorV);
    const bool grayscale = (anchorS < 0.14f);

    static constexpr float kHueOffsets[4] = {0.045f, -0.045f, 0.085f, -0.085f};
    static constexpr float kValScales[4] = {0.86f, 0.72f, 0.94f, 0.62f};
    int variantIdx = 0;
    while (result.size() < 5) {
        const float h = grayscale
            ? anchorH
            : std::fmod(anchorH + kHueOffsets[variantIdx % 4] + 1.0f, 1.0f);
        const float v = std::clamp(anchorV * kValScales[variantIdx % 4], 0.28f, 0.78f);
        const float s = grayscale ? anchorS : std::clamp(anchorS * 0.95f, 0.40f, 0.88f);
        result.push_back(QColor::fromHsvF(h, s, v));
        ++variantIdx;
    }

    return result;
}

void FullscreenWindow::setupUi() {
    leftColumn_ = new QWidget(this);
    leftColumn_->setObjectName(QStringLiteral("fullscreenLeftColumn"));

    coverWidget_ = new FullscreenCoverWidget(leftColumn_);

    titleLabel_ = new QLabel(leftColumn_);
    titleLabel_->setObjectName(QStringLiteral("fullscreenTitleLabel"));
    titleLabel_->setAlignment(Qt::AlignCenter);
    titleLabel_->setWordWrap(true);
    titleLabel_->setMaximumWidth(460);

    artistLabel_ = new QLabel(leftColumn_);
    artistLabel_->setObjectName(QStringLiteral("fullscreenArtistLabel"));
    artistLabel_->setAlignment(Qt::AlignCenter);
    artistLabel_->setWordWrap(true);
    artistLabel_->setMaximumWidth(460);

    shuffleBtn_ = new QToolButton(leftColumn_);
    shuffleBtn_->setObjectName(QStringLiteral("fullscreenShuffleButton"));
    shuffleBtn_->setText(QStringLiteral("🔀"));
    shuffleBtn_->setCheckable(true);
    shuffleBtn_->setChecked(playlist_.shuffle());
    shuffleBtn_->setFixedSize(36, 36);

    prevBtn_ = new QToolButton(leftColumn_);
    prevBtn_->setObjectName(QStringLiteral("fullscreenPrevButton"));
    prevBtn_->setText(QStringLiteral("⏮"));
    prevBtn_->setFixedSize(40, 40);

    playBtn_ = new QToolButton(leftColumn_);
    playBtn_->setObjectName(QStringLiteral("fullscreenPlayButton"));
    playBtn_->setText(QStringLiteral("▶"));
    playBtn_->setFixedSize(46, 46);

    nextBtn_ = new QToolButton(leftColumn_);
    nextBtn_->setObjectName(QStringLiteral("fullscreenNextButton"));
    nextBtn_->setText(QStringLiteral("⏭"));
    nextBtn_->setFixedSize(40, 40);

    repeatBtn_ = new QToolButton(leftColumn_);
    repeatBtn_->setObjectName(QStringLiteral("fullscreenRepeatButton"));
    repeatBtn_->setText(QStringLiteral("↻"));
    repeatBtn_->setCheckable(true);
    repeatBtn_->setFixedSize(36, 36);

    auto* transportRow = new QHBoxLayout;
    transportRow->setSpacing(12);
    transportRow->addStretch(1);
    transportRow->addWidget(shuffleBtn_);
    transportRow->addWidget(prevBtn_);
    transportRow->addWidget(playBtn_);
    transportRow->addWidget(nextBtn_);
    transportRow->addWidget(repeatBtn_);
    transportRow->addStretch(1);

    elapsedLabel_ = new QLabel(QStringLiteral("00:00"), leftColumn_);
    elapsedLabel_->setObjectName(QStringLiteral("fullscreenElapsedLabel"));
    elapsedLabel_->setMinimumWidth(42);
    elapsedLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    seekSlider_ = new QSlider(Qt::Horizontal, leftColumn_);
    seekSlider_->setObjectName(QStringLiteral("fullscreenSeekSlider"));
    const int maxDur = static_cast<int>(
        std::min<qint64>(engine_.durationMs(), std::numeric_limits<int>::max()));
    seekSlider_->setRange(0, std::max(0, maxDur));
    seekSlider_->setValue(static_cast<int>(
        std::min<qint64>(engine_.positionMs(), std::numeric_limits<int>::max())));
    seekSlider_->setMinimumWidth(220);

    durationLabel_ = new QLabel(QStringLiteral("00:00"), leftColumn_);
    durationLabel_->setObjectName(QStringLiteral("fullscreenDurationLabel"));
    durationLabel_->setMinimumWidth(42);
    durationLabel_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    auto* seekRow = new QHBoxLayout;
    seekRow->setSpacing(10);
    seekRow->addWidget(elapsedLabel_);
    seekRow->addWidget(seekSlider_, 1);
    seekRow->addWidget(durationLabel_);

    auto* seekWrap = new QWidget(leftColumn_);
    seekWrap->setMaximumWidth(460);
    auto* seekWrapLayout = new QVBoxLayout(seekWrap);
    seekWrapLayout->setContentsMargins(0, 0, 0, 0);
    seekWrapLayout->addLayout(seekRow);

    lyricsToggleBtn_ = new QToolButton(leftColumn_);
    lyricsToggleBtn_->setObjectName(QStringLiteral("fullscreenLyricsToggleButton"));
    lyricsToggleBtn_->setCheckable(true);
    lyricsToggleBtn_->setChecked(lyricsVisible_);
    lyricsToggleBtn_->setMinimumHeight(30);

    muteBtn_ = new QToolButton(leftColumn_);
    muteBtn_->setObjectName(QStringLiteral("fullscreenMuteButton"));
    muteBtn_->setText(QStringLiteral("🔊"));
    muteBtn_->setCheckable(true);
    muteBtn_->setFixedSize(32, 32);

    volumeSlider_ = new QSlider(Qt::Horizontal, leftColumn_);
    volumeSlider_->setObjectName(QStringLiteral("fullscreenVolumeSlider"));
    volumeSlider_->setRange(0, 100);
    volumeSlider_->setFixedWidth(104);

    exitBtn_ = new QToolButton(leftColumn_);
    exitBtn_->setObjectName(QStringLiteral("fullscreenExitButton"));
    exitBtn_->setText(QStringLiteral("⤢"));
    exitBtn_->setFixedSize(32, 32);

    auto* utilityRow = new QHBoxLayout;
    utilityRow->setSpacing(10);
    utilityRow->addStretch(1);
    utilityRow->addWidget(lyricsToggleBtn_);
    utilityRow->addWidget(muteBtn_);
    utilityRow->addWidget(volumeSlider_);
    utilityRow->addWidget(exitBtn_);
    utilityRow->addStretch(1);

    auto* leftLayout = new QVBoxLayout(leftColumn_);
    leftLayout->setContentsMargins(12, 16, 12, 16);
    leftLayout->setSpacing(10);
    leftLayout->addStretch(1);
    leftLayout->addWidget(coverWidget_, 0, Qt::AlignHCenter);
    leftLayout->addSpacing(8);
    leftLayout->addWidget(titleLabel_, 0, Qt::AlignHCenter);
    leftLayout->addWidget(artistLabel_, 0, Qt::AlignHCenter);
    leftLayout->addSpacing(8);
    leftLayout->addLayout(transportRow);
    leftLayout->addWidget(seekWrap, 0, Qt::AlignHCenter);
    leftLayout->addSpacing(4);
    leftLayout->addLayout(utilityRow);
    leftLayout->addStretch(1);

    lyricsContainer_ = new QWidget(this);
    lyricsContainer_->setObjectName(QStringLiteral("fullscreenLyricsContainer"));
    lyricsStack_ = new QStackedWidget(lyricsContainer_);

    syncedList_ = new QListWidget(lyricsStack_);
    syncedList_->setObjectName(QStringLiteral("fullscreenSyncedLyricsList"));
    syncedList_->setItemDelegate(new FullscreenLyricsDelegate(syncedList_));
    syncedList_->setFrameShape(QFrame::NoFrame);
    syncedList_->setWordWrap(true);
    syncedList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    syncedList_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    syncedList_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    syncedList_->setSelectionMode(QAbstractItemView::NoSelection);
    syncedList_->setFocusPolicy(Qt::NoFocus);
    syncedList_->setMouseTracking(true);
    syncedList_->viewport()->setAutoFillBackground(false);
    syncedList_->viewport()->setCursor(Qt::PointingHandCursor);

    plainText_ = new QTextEdit(lyricsStack_);
    plainText_->setObjectName(QStringLiteral("fullscreenLyricsText"));
    plainText_->setReadOnly(true);
    plainText_->setAcceptRichText(false);
    plainText_->setFrameShape(QFrame::NoFrame);
    plainText_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    plainText_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    plainText_->setFocusPolicy(Qt::NoFocus);
    plainText_->viewport()->setAutoFillBackground(false);

    lyricsStack_->addWidget(syncedList_);
    lyricsStack_->addWidget(plainText_);
    lyricsStack_->setCurrentWidget(plainText_);

    auto* lyricsLayout = new QVBoxLayout(lyricsContainer_);
    lyricsLayout->setContentsMargins(16, 24, 16, 24);
    lyricsLayout->addWidget(lyricsStack_, 1);

    scrollAnim_ = new QPropertyAnimation(syncedList_->verticalScrollBar(), "value", this);
    scrollAnim_->setDuration(300);
    scrollAnim_->setEasingCurve(QEasingCurve::OutCubic);

    leftSpacer_ = new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum);
    rightSpacer_ = new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum);

    rootLayout_ = new QHBoxLayout(this);
    rootLayout_->setContentsMargins(48, 32, 48, 32);
    rootLayout_->setSpacing(36);
    rootLayout_->addItem(leftSpacer_);
    rootLayout_->addWidget(leftColumn_);
    rootLayout_->addWidget(lyricsContainer_);
    rootLayout_->addItem(rightSpacer_);
}

void FullscreenWindow::setupConnections() {
    connect(prevBtn_, &QToolButton::clicked, this, &FullscreenWindow::prevRequested);
    connect(nextBtn_, &QToolButton::clicked, this, &FullscreenWindow::nextRequested);
    connect(exitBtn_, &QToolButton::clicked, this, &FullscreenWindow::exitRequested);

    connect(playBtn_, &QToolButton::clicked, this, [this] {
        if (engine_.isPlaying()) {
            engine_.pause();
        } else {
            if (playlist_.currentIndex() < 0 && playlist_.size() > 0) {
                playlist_.setCurrentIndex(0);
            }
            engine_.play();
        }
    });

    connect(shuffleBtn_, &QToolButton::toggled, this, [this](bool on) {
        if (playlist_.shuffle() != on) playlist_.setShuffle(on);
    });

    connect(repeatBtn_, &QToolButton::clicked, this, [this] {
        switch (playlist_.repeat()) {
        case Playlist::Repeat::Off:
            playlist_.setRepeat(Playlist::Repeat::Track);
            break;
        case Playlist::Repeat::Track:
            playlist_.setRepeat(Playlist::Repeat::Playlist);
            break;
        case Playlist::Repeat::Playlist:
            playlist_.setRepeat(Playlist::Repeat::Off);
            break;
        }
        refreshRepeatButton();
    });

    connect(lyricsToggleBtn_, &QToolButton::toggled, this, [this](bool checked) {
        setLyricsVisible(checked);
        QSettings().setValue(QStringLiteral("fullscreen/showLyrics"), checked);
    });

    connect(muteBtn_, &QToolButton::clicked, this, &FullscreenWindow::toggleMute);

    connect(volumeSlider_, &QSlider::valueChanged, this, [this](int value) {
        muted_ = (value == 0);
        if (value > 0) volumeBeforeMute_ = value;
        engine_.setVolume(static_cast<float>(value));
        refreshVolumeUi(value);
    });

    connect(seekSlider_, &QSlider::sliderPressed, this, [this] { seeking_ = true; });
    connect(seekSlider_, &QSlider::sliderMoved, this,
            [this](int ms) { refreshTime(ms); });
    connect(seekSlider_, &QSlider::sliderReleased, this, [this] {
        seeking_ = false;
        engine_.seek(seekSlider_->value());
    });
    connect(seekSlider_, &QSlider::valueChanged, this, [this](int ms) {
        if (!updatingSeek_ && !seeking_) {
            engine_.seek(ms);
            refreshTime(ms);
        }
    });

    connect(syncedList_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item == nullptr) return;
        engine_.seek(item->data(Qt::UserRole).toLongLong());
    });
    connect(syncedList_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        if (item == nullptr) return;
        engine_.seek(item->data(Qt::UserRole).toLongLong());
    });

    connect(&engine_, &AudioEngine::stateChanged, this,
            &FullscreenWindow::refreshPlaybackState);
    connect(&engine_, &AudioEngine::durationChanged, this, [this](qint64 ms) {
        updatingSeek_ = true;
        const int maxRange = static_cast<int>(
            std::clamp<qint64>(ms, 0, std::numeric_limits<int>::max()));
        seekSlider_->setRange(0, maxRange);
        updatingSeek_ = false;
        refreshTime(seeking_ ? seekSlider_->value() : engine_.positionMs());
    });
    connect(&engine_, &AudioEngine::positionChanged, this, [this](qint64 ms) {
        if (!seeking_) {
            updatingSeek_ = true;
            const int clamped = static_cast<int>(
                std::clamp<qint64>(ms, 0, std::numeric_limits<int>::max()));
            seekSlider_->setValue(clamped);
            updatingSeek_ = false;
            refreshTime(ms);
        }
        setPositionMs(ms);
    });
    connect(&engine_, &AudioEngine::volumeChanged, this, [this](float vol) {
        refreshVolumeUi(qRound(vol));
    });

    connect(&playlist_, &Playlist::currentChanged, this, [this](int) { refreshTrack(); });
    connect(&playlist_, &Playlist::changed, this, [this] {
        refreshTrack();
        const QSignalBlocker blocker(shuffleBtn_);
        shuffleBtn_->setChecked(playlist_.shuffle());
    });
    connect(&playlist_, &Playlist::repeatChanged, this,
            &FullscreenWindow::refreshRepeatButton);
}

void FullscreenWindow::applyStyleSheet() {
    // Do NOT set background-color on QWidget#fullscreenPlayerWindow so paintEvent draws
    // the living adaptive background uninterrupted.
    setStyleSheet(QStringLiteral(
        "#fullscreenPlayerWindow QLabel {"
        "  color: rgba(255, 255, 255, 235);"
        "  background: transparent;"
        "}"
        "#fullscreenPlayerWindow QLabel#fullscreenTitleLabel {"
        "  color: #ffffff;"
        "  font-size: 22px;"
        "  font-weight: 700;"
        "}"
        "#fullscreenPlayerWindow QLabel#fullscreenArtistLabel {"
        "  color: rgba(255, 255, 255, 185);"
        "  font-size: 14px;"
        "}"
        "#fullscreenPlayerWindow QLabel#fullscreenElapsedLabel,"
        "#fullscreenPlayerWindow QLabel#fullscreenDurationLabel {"
        "  color: rgba(255, 255, 255, 175);"
        "  font-size: 12px;"
        "}"
        "#fullscreenPlayerWindow QToolButton {"
        "  background-color: rgba(255, 255, 255, 18);"
        "  color: rgba(255, 255, 255, 225);"
        "  border: 1px solid rgba(255, 255, 255, 28);"
        "  border-radius: 18px;"
        "  padding: 4px 10px;"
        "  font-size: 14px;"
        "}"
        "#fullscreenPlayerWindow QToolButton:hover {"
        "  background-color: rgba(255, 255, 255, 38);"
        "  border-color: rgba(255, 255, 255, 65);"
        "}"
        "#fullscreenPlayerWindow QToolButton:pressed {"
        "  background-color: rgba(255, 255, 255, 55);"
        "}"
        "#fullscreenPlayerWindow QToolButton:checked {"
        "  background-color: rgba(255, 255, 255, 64);"
        "  border-color: rgba(255, 255, 255, 140);"
        "  color: #ffffff;"
        "}"
        "#fullscreenPlayerWindow QToolButton#fullscreenPlayButton {"
        "  background-color: #ffffff;"
        "  color: #141418;"
        "  border: none;"
        "  border-radius: 23px;"
        "  font-size: 17px;"
        "  font-weight: bold;"
        "}"
        "#fullscreenPlayerWindow QToolButton#fullscreenPlayButton:hover {"
        "  background-color: rgba(255, 255, 255, 230);"
        "}"
        "#fullscreenPlayerWindow QToolButton#fullscreenLyricsToggleButton {"
        "  border-radius: 15px;"
        "  padding: 4px 14px;"
        "  font-size: 12px;"
        "}"
        "#fullscreenPlayerWindow QSlider::groove:horizontal {"
        "  height: 5px;"
        "  background: rgba(255, 255, 255, 50);"
        "  border-radius: 2px;"
        "}"
        "#fullscreenPlayerWindow QSlider::sub-page:horizontal {"
        "  background: rgba(255, 255, 255, 235);"
        "  border-radius: 2px;"
        "}"
        "#fullscreenPlayerWindow QSlider::add-page:horizontal {"
        "  background: transparent;"
        "}"
        "#fullscreenPlayerWindow QSlider::handle:horizontal {"
        "  width: 12px;"
        "  height: 12px;"
        "  margin: -4px 0;"
        "  border-radius: 6px;"
        "  background: #ffffff;"
        "  border: none;"
        "}"
        "#fullscreenPlayerWindow QTextEdit#fullscreenLyricsText {"
        "  background: transparent;"
        "  color: rgba(255, 255, 255, 215);"
        "  border: none;"
        "  font-size: 20px;"
        "}"
        "#fullscreenPlayerWindow QListWidget#fullscreenSyncedLyricsList {"
        "  background: transparent;"
        "  border: none;"
        "  outline: none;"
        "}"));
}

void FullscreenWindow::retranslateUi() {
    shuffleBtn_->setToolTip(tr("Перемешать"));
    exitBtn_->setToolTip(tr("Выйти из полноэкранного режима"));
    lyricsToggleBtn_->setText(tr("Текст"));
    lyricsToggleBtn_->setToolTip(
        lyricsVisible_ ? tr("Скрыть текст песни") : tr("Показать текст песни"));
    syncedList_->setToolTip(tr("Нажмите на строку для перемотки"));
    refreshRepeatButton();
    refreshVolumeUi(volumeSlider_->value());
    if (playlist_.current() == nullptr) {
        titleLabel_->setText(tr("—"));
    }
    updateLyricsDisplay();
}

void FullscreenWindow::showLyricsLoading() {
    lyricsState_ = LyricsState::Loading;
    lastPositionMs_ = 0;
    updateLyricsDisplay();
}

void FullscreenWindow::showLyrics(const LyricsResult& result) {
    lyricsState_ = LyricsState::Result;
    lastLyricsResult_ = result;
    updateLyricsDisplay();
}

void FullscreenWindow::clearLyrics() {
    lyricsState_ = LyricsState::Empty;
    lastLyricsResult_ = LyricsResult{};
    lastPositionMs_ = 0;
    updateLyricsDisplay();
}

void FullscreenWindow::setLyricsVisible(bool visible) {
    if (lyricsVisible_ != visible) {
        lyricsVisible_ = visible;
    }
    if (lyricsToggleBtn_->isChecked() != visible) {
        const QSignalBlocker blocker(lyricsToggleBtn_);
        lyricsToggleBtn_->setChecked(visible);
    }
    lyricsToggleBtn_->setToolTip(
        lyricsVisible_ ? tr("Скрыть текст песни") : tr("Показать текст песни"));
    applyLyricsVisibility();
    updateCoverSize();
}

bool FullscreenWindow::isLyricsVisible() const {
    return lyricsVisible_;
}

void FullscreenWindow::applyLyricsVisibility() {
    lyricsContainer_->setVisible(lyricsVisible_);
    if (lyricsVisible_) {
        rootLayout_->setStretch(0, 0);
        rootLayout_->setStretch(1, 5);
        rootLayout_->setStretch(2, 6);
        rootLayout_->setStretch(3, 0);
    } else {
        rootLayout_->setStretch(0, 1);
        rootLayout_->setStretch(1, 0);
        rootLayout_->setStretch(2, 0);
        rootLayout_->setStretch(3, 1);
    }
}

void FullscreenWindow::updateCoverSize() {
    const int h = height() > 0 ? height() : 720;
    const int w = width() > 0 ? width() : 1280;
    const double ratio = lyricsVisible_ ? 0.42 : 0.48;
    const int maxByHeight = std::clamp(qRound(h * ratio), 200, lyricsVisible_ ? 420 : 480);
    const int maxByWidth = lyricsVisible_ ? std::max(200, qRound(w * 0.34))
                                          : std::max(200, qRound(w * 0.55));
    coverWidget_->setTargetSize(std::min(maxByHeight, maxByWidth));
}

void FullscreenWindow::setPositionMs(qint64 positionMs) {
    lastPositionMs_ = positionMs;
    if (syncedLines_.isEmpty()) return;

    const int nextIndex = activeLrcLineIndex(syncedLines_, positionMs);
    if (nextIndex == activeLine_) return;

    if (activeLine_ >= 0 && activeLine_ < syncedList_->count()) {
        if (auto* prev = syncedList_->item(activeLine_)) {
            prev->setData(Qt::UserRole + 1, false);
        }
    }
    activeLine_ = nextIndex;
    if (activeLine_ >= 0 && activeLine_ < syncedList_->count()) {
        if (auto* cur = syncedList_->item(activeLine_)) {
            cur->setData(Qt::UserRole + 1, true);
        }
    }
    syncedList_->viewport()->update();
    scrollToActiveLine();
}

void FullscreenWindow::scrollToActiveLine() {
    if (activeLine_ < 0 || activeLine_ >= syncedList_->count()) return;
    QListWidgetItem* item = syncedList_->item(activeLine_);
    if (item == nullptr) return;

    const QRect itemRect = syncedList_->visualItemRect(item);
    QScrollBar* bar = syncedList_->verticalScrollBar();
    if (!itemRect.isValid() || bar == nullptr) return;

    const int vh = syncedList_->viewport()->height();
    if (vh <= 0) return;

    const int target = std::clamp(
        bar->value() + itemRect.center().y() - qRound(vh * 0.42),
        bar->minimum(),
        bar->maximum());

    if (scrollAnim_->state() == QAbstractAnimation::Running) {
        scrollAnim_->stop();
    }
    scrollAnim_->setStartValue(bar->value());
    scrollAnim_->setEndValue(target);
    scrollAnim_->start();
}

void FullscreenWindow::updateLyricsDisplay() {
    auto showPlain = [this](const QString& content) {
        syncedLines_.clear();
        syncedList_->clear();
        activeLine_ = -1;
        lyricsStack_->setCurrentWidget(plainText_);
        plainText_->setPlainText(content);
    };

    switch (lyricsState_) {
    case LyricsState::Empty:
        showPlain(tr("Здесь появится текст песни…"));
        return;
    case LyricsState::Loading:
        showPlain(tr("Загрузка текста…"));
        return;
    case LyricsState::Result:
        break;
    }

    switch (lastLyricsResult_.status) {
    case LyricsResult::Status::Ok: {
        const QVector<LrcLine> parsed = parseLrc(lastLyricsResult_.synced);
        if (!parsed.isEmpty()) {
            syncedLines_ = parsed;
            syncedList_->clear();
            activeLine_ = -1;
            for (const LrcLine& line : syncedLines_) {
                auto* item = new QListWidgetItem(line.text, syncedList_);
                item->setData(Qt::UserRole, line.timeMs);
                item->setData(Qt::UserRole + 1, false);
            }
            lyricsStack_->setCurrentWidget(syncedList_);
            syncedList_->doItemsLayout();
            setPositionMs(lastPositionMs_);
            return;
        }
        const QString fallback = !lastLyricsResult_.plain.isEmpty()
            ? lastLyricsResult_.plain
            : lastLyricsResult_.synced;
        showPlain(fallback.isEmpty() ? tr("Текст песни не найден.") : fallback);
        return;
    }
    case LyricsResult::Status::Instrumental:
        showPlain(tr("Инструментальная композиция (без текста)."));
        return;
    case LyricsResult::Status::NotFound:
        showPlain(tr("Текст песни не найден."));
        return;
    case LyricsResult::Status::Error: {
        QString msg = lastLyricsResult_.error.isEmpty()
            ? tr("Не удалось загрузить текст песни.")
            : QCoreApplication::translate("App", lastLyricsResult_.error.toUtf8().constData());
        if (msg.isEmpty()) msg = lastLyricsResult_.error;
        showPlain(msg);
        return;
    }
    }
}

void FullscreenWindow::refreshTrack() {
    const Track* track = playlist_.current();
    if (track == nullptr) {
        coverWidget_->clearCover();
        titleLabel_->setText(tr("—"));
        artistLabel_->clear();
        setAdaptiveImage(QImage());
        return;
    }

    QImage img;
    if (!track->coverData.isEmpty() && img.loadFromData(track->coverData)) {
        coverWidget_->setCover(QPixmap::fromImage(img));
        setAdaptiveImage(img);
    } else {
        coverWidget_->clearCover();
        setAdaptiveImage(QImage());
    }

    QString title = track->title;
    if (title.isEmpty()) {
        title = QString::fromStdString(track->path.filename().string());
    }
    titleLabel_->setText(title);
    artistLabel_->setText(track->artist);
}

void FullscreenWindow::setAdaptiveImage(const QImage& image) {
    const QVector<QColor> extracted = extractAdaptiveColors(image);
    fromPalette_ = currentPalette_;
    for (int i = 0; i < 5; ++i) {
        targetPalette_[static_cast<std::size_t>(i)] =
            i < extracted.size() ? extracted[i] : fallbackPalette()[static_cast<std::size_t>(i)];
    }
    paletteBlend_ = isVisible() ? 0.0 : 1.0;
    if (!isVisible()) currentPalette_ = targetPalette_;
    blurredBackdrop_ = buildBlurredBackdrop(image);
    update();
}

void FullscreenWindow::refreshPlaybackState(bool playing) {
    playBtn_->setText(playing ? QStringLiteral("⏸") : QStringLiteral("▶"));
}

void FullscreenWindow::refreshTime(qint64 shownMs) {
    elapsedLabel_->setText(formatMs(shownMs));
    durationLabel_->setText(formatMs(engine_.durationMs()));
}

void FullscreenWindow::refreshRepeatButton() {
    switch (playlist_.repeat()) {
    case Playlist::Repeat::Off:
        repeatBtn_->setChecked(false);
        repeatBtn_->setText(QStringLiteral("↻"));
        repeatBtn_->setToolTip(tr("Повтор: выкл"));
        break;
    case Playlist::Repeat::Track:
        repeatBtn_->setChecked(true);
        repeatBtn_->setText(QStringLiteral("↻1"));
        repeatBtn_->setToolTip(tr("Повтор: трек"));
        break;
    case Playlist::Repeat::Playlist:
        repeatBtn_->setChecked(true);
        repeatBtn_->setText(QStringLiteral("↻"));
        repeatBtn_->setToolTip(tr("Повтор: список"));
        break;
    }
}

void FullscreenWindow::refreshVolumeUi(int value) {
    const QSignalBlocker sliderBlocker(volumeSlider_);
    const QSignalBlocker muteBlocker(muteBtn_);
    volumeSlider_->setValue(value);
    const bool muted = (value == 0);
    muted_ = muted;
    muteBtn_->setChecked(muted);
    muteBtn_->setText(muted ? QStringLiteral("🔇") : QStringLiteral("🔊"));
    const QString tip = tr("Громкость: %1%").arg(value);
    volumeSlider_->setToolTip(tip);
    muteBtn_->setToolTip(tip);
}

void FullscreenWindow::toggleMute() {
    if (!muted_) {
        volumeBeforeMute_ = volumeSlider_->value();
        if (volumeBeforeMute_ <= 0) volumeBeforeMute_ = 100;
        engine_.setVolume(0.0f);
    } else {
        engine_.setVolume(static_cast<float>(volumeBeforeMute_));
    }
}

void FullscreenWindow::tickBackground() {
    if (!bgClock_.isValid()) {
        bgClock_.start();
        return;
    }
    const qreal dt = std::clamp(bgClock_.restart() / 1000.0, 0.0, 0.1);
    const qreal speed = engine_.isPlaying() ? 1.0 : 0.35;
    phase_ += dt * speed;

    if (paletteBlend_ < 1.0) {
        paletteBlend_ = std::min(1.0, paletteBlend_ + dt / 0.8);
        for (std::size_t i = 0; i < currentPalette_.size(); ++i) {
            currentPalette_[i] = lerpColor(fromPalette_[i], targetPalette_[i], paletteBlend_);
        }
    }
    update();
}

void FullscreenWindow::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF r(rect());
    if (r.isEmpty()) return;

    // 1. Base dark gradient derived from primary adaptive color.
    QLinearGradient base(r.topLeft(), r.bottomRight());
    base.setColorAt(0.0, currentPalette_[0].darker(230));
    base.setColorAt(1.0, QColor(9, 10, 15));
    painter.fillRect(r, base);

    // 2. Soft drifting blurred album art layer when cover exists.
    if (!blurredBackdrop_.isNull()) {
        painter.save();
        painter.setOpacity(0.30);
        const qreal scale = 1.35 * std::max(r.width() / blurredBackdrop_.width(),
                                            r.height() / blurredBackdrop_.height());
        const qreal drawW = blurredBackdrop_.width() * scale;
        const qreal drawH = blurredBackdrop_.height() * scale;
        const qreal dx = std::sin(phase_ * 0.23) * r.width() * 0.05;
        const qreal dy = std::cos(phase_ * 0.19) * r.height() * 0.05;
        const QRectF target((r.width() - drawW) / 2.0 + dx,
                            (r.height() - drawH) / 2.0 + dy,
                            drawW, drawH);
        painter.drawImage(target, blurredBackdrop_);
        painter.restore();
    }

    // 3. Five overlapping living radial color orbs on non-repeating Lissajous paths.
    struct OrbSpec {
        qreal fx;
        qreal fy;
        qreal px;
        qreal py;
        qreal baseRadius;
        int alpha;
    };
    static constexpr std::array<OrbSpec, 5> kOrbs = {{
        {0.29, 0.37, 0.2, 1.1, 0.62, 175},
        {0.41, 0.23, 1.7, 2.4, 0.56, 155},
        {0.17, 0.43, 3.1, 0.5, 0.66, 145},
        {0.31, 0.19, 4.3, 3.8, 0.52, 135},
        {0.23, 0.33, 5.2, 2.0, 0.58, 125},
    }};
    const qreal maxDim = std::max(r.width(), r.height());
    for (std::size_t i = 0; i < kOrbs.size(); ++i) {
        const OrbSpec& spec = kOrbs[i];
        const qreal cx = r.width() * (0.5 + 0.36 * std::sin(phase_ * spec.fx + spec.px));
        const qreal cy = r.height() * (0.5 + 0.36 * std::cos(phase_ * spec.fy + spec.py));
        const qreal breath = 1.0 + 0.10 * std::sin(phase_ * (0.27 + i * 0.07) + spec.py);
        const qreal radius = maxDim * spec.baseRadius * breath;

        QColor center = currentPalette_[i];
        center.setAlpha(spec.alpha);
        QColor edge = center;
        edge.setAlpha(0);

        QRadialGradient orb(QPointF(cx, cy), radius);
        orb.setColorAt(0.0, center);
        orb.setColorAt(0.55, QColor(center.red(), center.green(), center.blue(),
                                    spec.alpha / 3));
        orb.setColorAt(1.0, edge);
        painter.fillRect(r, orb);
    }

    // 4. Contrast scrim + edge vignette to guarantee crisp white typography.
    QRadialGradient scrim(r.center(), maxDim * 0.78);
    scrim.setColorAt(0.0, QColor(8, 8, 12, 65));
    scrim.setColorAt(1.0, QColor(5, 5, 10, 155));
    painter.fillRect(r, scrim);
}

void FullscreenWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateCoverSize();
    if (syncedList_ != nullptr && !syncedLines_.isEmpty()) {
        syncedList_->doItemsLayout();
    }
}

void FullscreenWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    updateCoverSize();
    bgClock_.restart();
    if (!bgTimer_->isActive()) bgTimer_->start();
    if (activeLine_ >= 0) {
        QTimer::singleShot(0, this, &FullscreenWindow::scrollToActiveLine);
    }
}

void FullscreenWindow::hideEvent(QHideEvent* event) {
    bgTimer_->stop();
    QWidget::hideEvent(event);
}

void FullscreenWindow::closeEvent(QCloseEvent* event) {
    event->ignore();
    hide();
    emit exitRequested();
}

void FullscreenWindow::keyPressEvent(QKeyEvent* event) {
    if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_M) {
        toggleMute();
        event->accept();
        return;
    }

    if (event->modifiers() == Qt::NoModifier) {
        switch (event->key()) {
        case Qt::Key_Escape:
        case Qt::Key_F11:
        case Qt::Key_F:
            emit exitRequested();
            event->accept();
            return;
        case Qt::Key_Space:
            if (engine_.isPlaying()) {
                engine_.pause();
            } else {
                if (playlist_.currentIndex() < 0 && playlist_.size() > 0) {
                    playlist_.setCurrentIndex(0);
                }
                engine_.play();
            }
            event->accept();
            return;
        case Qt::Key_Left:
            if (engine_.durationMs() > 0) {
                engine_.seek(std::max<qint64>(0, engine_.positionMs() - 5000));
            }
            event->accept();
            return;
        case Qt::Key_Right:
            if (engine_.durationMs() > 0) {
                engine_.seek(std::min<qint64>(engine_.durationMs(),
                                              engine_.positionMs() + 5000));
            }
            event->accept();
            return;
        case Qt::Key_Up:
        case Qt::Key_Down: {
            const float delta = (event->key() == Qt::Key_Up) ? 5.0f : -5.0f;
            engine_.setVolume(std::clamp(engine_.volume() + delta, 0.0f, 100.0f));
            event->accept();
            return;
        }
        case Qt::Key_N:
            emit nextRequested();
            event->accept();
            return;
        case Qt::Key_P:
            emit prevRequested();
            event->accept();
            return;
        case Qt::Key_L:
            lyricsToggleBtn_->toggle();
            event->accept();
            return;
        default:
            break;
        }
    }

    QWidget::keyPressEvent(event);
}

void FullscreenWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
    QWidget::changeEvent(event);
}
