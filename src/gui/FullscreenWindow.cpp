#include "gui/FullscreenWindow.hpp"

#include "audio/AudioEngine.hpp"
#include "gui/ClickableSlider.hpp"
#include "gui/TransportIcons.hpp"
#include "library/Playlist.hpp"
#include "library/Track.hpp"
#include "lyrics/LyricsSync.hpp"

#include <QAbstractItemView>
#include <QAction>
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
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPropertyAnimation>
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
#include <QTextLayout>
#include <QTextOption>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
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

QString formatWrappedText(const QString& text, const QFont& font, int maxWidth,
                          int maxLines, int& outHeight) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || maxWidth <= 0 || maxLines <= 0) {
        outHeight = 0;
        return {};
    }

    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);

    QTextLayout layout(trimmed, font);
    layout.setTextOption(option);
    layout.beginLayout();

    QStringList lines;
    int lastLineStart = 0;
    qreal totalHeight = 0.0;
    bool overflow = false;

    while (true) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(maxWidth);
        if (lines.size() == maxLines) {
            overflow = true;
            break;
        }
        lastLineStart = line.textStart();
        lines.append(trimmed.mid(line.textStart(), line.textLength()).trimmed());
        totalHeight += line.height();
    }
    layout.endLayout();

    if (overflow && !lines.isEmpty()) {
        lines.last() = QFontMetrics(font).elidedText(
            trimmed.mid(lastLineStart).trimmed(), Qt::ElideRight, maxWidth);
    }

    outHeight = std::max(QFontMetrics(font).height(), qCeil(totalHeight)) + 4;
    return lines.join(QLatin1Char('\n'));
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

    lyricsVisible_ =
        QSettings().value(QStringLiteral("fullscreen/showLyrics"), true).toBool();

    setupUi();
    setupConnections();
    applyStyleSheet();

    bgTimer_ = new QTimer(this);
    bgTimer_->setInterval(42);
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
    return AdaptiveBackdrop::extractColors(image, false);
}

void FullscreenWindow::setupUi() {
    leftColumn_ = new QWidget(this);
    leftColumn_->setObjectName(QStringLiteral("fullscreenLeftColumn"));

    coverWidget_ = new FullscreenCoverWidget(leftColumn_);

    titleLabel_ = new QLabel(leftColumn_);
    titleLabel_->setObjectName(QStringLiteral("fullscreenTitleLabel"));
    titleLabel_->setAlignment(Qt::AlignCenter);
    titleLabel_->setWordWrap(false);
    QFont titleFont = titleLabel_->font();
    titleFont.setPixelSize(22);
    titleFont.setBold(true);
    titleLabel_->setFont(titleFont);

    artistLabel_ = new QLabel(leftColumn_);
    artistLabel_->setObjectName(QStringLiteral("fullscreenArtistLabel"));
    artistLabel_->setAlignment(Qt::AlignCenter);
    artistLabel_->setWordWrap(false);
    QFont artistFont = artistLabel_->font();
    artistFont.setPixelSize(14);
    artistLabel_->setFont(artistFont);

    const QColor transportColor(255, 255, 255);
    const QColor transportChecked(255, 255, 255);

    shuffleBtn_ = new QToolButton(leftColumn_);
    shuffleBtn_->setObjectName(QStringLiteral("fullscreenShuffleButton"));
    shuffleBtn_->setIcon(
        makeTransportIcon(TransportIcon::Shuffle, transportColor, transportChecked));
    shuffleBtn_->setIconSize(QSize(18, 18));
    shuffleBtn_->setCheckable(true);
    shuffleBtn_->setChecked(playlist_.shuffle());
    shuffleBtn_->setFixedSize(36, 36);

    prevBtn_ = new QToolButton(leftColumn_);
    prevBtn_->setObjectName(QStringLiteral("fullscreenPrevButton"));
    prevBtn_->setIcon(
        makeTransportIcon(TransportIcon::Previous, transportColor, transportChecked));
    prevBtn_->setIconSize(QSize(20, 20));
    prevBtn_->setFixedSize(40, 40);

    playBtn_ = new QToolButton(leftColumn_);
    playBtn_->setObjectName(QStringLiteral("fullscreenPlayButton"));
    playBtn_->setIcon(makeTransportIcon(TransportIcon::Play, QColor(QStringLiteral("#141418"))));
    playBtn_->setIconSize(QSize(24, 24));
    playBtn_->setFixedSize(46, 46);

    nextBtn_ = new QToolButton(leftColumn_);
    nextBtn_->setObjectName(QStringLiteral("fullscreenNextButton"));
    nextBtn_->setIcon(
        makeTransportIcon(TransportIcon::Next, transportColor, transportChecked));
    nextBtn_->setIconSize(QSize(20, 20));
    nextBtn_->setFixedSize(40, 40);

    repeatBtn_ = new QToolButton(leftColumn_);
    repeatBtn_->setObjectName(QStringLiteral("fullscreenRepeatButton"));
    repeatBtn_->setIcon(
        makeTransportIcon(TransportIcon::Repeat, transportColor, transportChecked));
    repeatBtn_->setIconSize(QSize(18, 18));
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

    seekSlider_ = new ClickableSlider(Qt::Horizontal, leftColumn_);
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
    muteBtn_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    muteBtn_->setIconSize(QSize(20, 20));
    muteBtn_->setCheckable(true);
    muteBtn_->setFixedSize(32, 32);

    volumeSlider_ = new ClickableSlider(Qt::Horizontal, leftColumn_);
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
    syncedList_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(syncedList_, &QWidget::customContextMenuRequested, this,
            &FullscreenWindow::showLyricsContextMenu);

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
        const qint64 timeMs = item->data(Qt::UserRole).toLongLong();
        engine_.seek(std::max<qint64>(0, timeMs - syncOffsetMs_));
    });
    connect(syncedList_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        if (item == nullptr) return;
        const qint64 timeMs = item->data(Qt::UserRole).toLongLong();
        engine_.seek(std::max<qint64>(0, timeMs - syncOffsetMs_));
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
        "#fullscreenPlayerWindow QToolButton#fullscreenMuteButton,"
        "#fullscreenPlayerWindow QToolButton#fullscreenExitButton {"
        "  padding: 0;"
        "  border-radius: 16px;"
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
    prevBtn_->setToolTip(tr("Предыдущий трек"));
    nextBtn_->setToolTip(tr("Следующий трек"));
    exitBtn_->setToolTip(tr("Выйти из полноэкранного режима"));
    lyricsToggleBtn_->setText(tr("Текст"));
    lyricsToggleBtn_->setToolTip(
        lyricsVisible_ ? tr("Скрыть текст песни") : tr("Показать текст песни"));
    syncedList_->setToolTip(tr("Нажмите на строку для перемотки"));
    refreshRepeatButton();
    refreshVolumeUi(volumeSlider_->value());
    if (playlist_.current() == nullptr) {
        rawTitle_ = tr("—");
        rawArtist_.clear();
        updateTrackLabels();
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
    updateTrackLabels();
}

void FullscreenWindow::updateTrackLabels() {
    if (titleLabel_ == nullptr || artistLabel_ == nullptr) return;

    const int coverSide = coverWidget_ != nullptr ? coverWidget_->width() : 280;
    const int maxAvail = (leftColumn_ != nullptr && leftColumn_->width() > 40)
                             ? leftColumn_->width() - 24
                             : 460;
    const int upperBound = std::max(240, std::min(460, maxAvail));
    const int textWidth = std::clamp(std::max(coverSide + 60, 320), 240, upperBound);

    titleLabel_->ensurePolished();
    artistLabel_->ensurePolished();

    int titleH = 0;
    const QString wrappedTitle =
        formatWrappedText(rawTitle_, titleLabel_->font(), textWidth, 2, titleH);
    titleLabel_->setFixedWidth(textWidth);
    titleLabel_->setFixedHeight(std::max(titleH, QFontMetrics(titleLabel_->font()).height() + 4));
    titleLabel_->setText(wrappedTitle);
    titleLabel_->setToolTip(wrappedTitle.contains(QChar(0x2026)) ? rawTitle_ : QString());

    if (rawArtist_.trimmed().isEmpty()) {
        artistLabel_->clear();
        artistLabel_->setToolTip(QString());
        artistLabel_->setVisible(false);
    } else {
        int artistH = 0;
        const QString wrappedArtist =
            formatWrappedText(rawArtist_, artistLabel_->font(), textWidth, 2, artistH);
        artistLabel_->setVisible(true);
        artistLabel_->setFixedWidth(textWidth);
        artistLabel_->setFixedHeight(artistH);
        artistLabel_->setText(wrappedArtist);
        artistLabel_->setToolTip(wrappedArtist.contains(QChar(0x2026)) ? rawArtist_ : QString());
    }
}

void FullscreenWindow::setSyncOffsetMs(qint64 offsetMs) {
    if (syncOffsetMs_ == offsetMs) return;
    syncOffsetMs_ = offsetMs;
    if (!syncedLines_.isEmpty()) setPositionMs(lastPositionMs_);
}

qint64 FullscreenWindow::syncOffsetMs() const {
    return syncOffsetMs_;
}

void FullscreenWindow::showLyricsContextMenu(const QPoint& pos) {
    QMenu menu(syncedList_);
    const QString signedOffset =
        (syncOffsetMs_ > 0 ? QStringLiteral("+") : QString()) +
        QString::number(syncOffsetMs_);
    QAction* info = menu.addAction(
        tr("Смещение текста: %1 мс").arg(signedOffset));
    info->setEnabled(false);

    QAction* earlier = menu.addAction(tr("Текст раньше на 0,5 с"));
    QAction* later = menu.addAction(tr("Текст позже на 0,5 с"));
    QAction* reset = menu.addAction(tr("Сбросить смещение текста"));
    reset->setEnabled(syncOffsetMs_ != 0);

    QAction* chosen = menu.exec(syncedList_->viewport()->mapToGlobal(pos));
    if (chosen == earlier) {
        emit syncOffsetAdjustRequested(lyrics_sync::kStepMs);
    } else if (chosen == later) {
        emit syncOffsetAdjustRequested(-lyrics_sync::kStepMs);
    } else if (chosen == reset) {
        emit syncOffsetResetRequested();
    }
}

void FullscreenWindow::setPositionMs(qint64 positionMs) {
    lastPositionMs_ = positionMs;
    if (syncedLines_.isEmpty()) return;

    const int nextIndex =
        activeLrcLineIndex(syncedLines_, positionMs + syncOffsetMs_);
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
        rawTitle_ = tr("—");
        rawArtist_.clear();
        updateTrackLabels();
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
    rawTitle_ = title;
    rawArtist_ = track->artist;
    updateTrackLabels();
}

void FullscreenWindow::setAdaptiveImage(const QImage& image) {
    backdrop_.setImage(image, isVisible());
    update();
}

void FullscreenWindow::refreshPlaybackState(bool playing) {
    playBtn_->setIcon(makeTransportIcon(playing ? TransportIcon::Pause
                                                : TransportIcon::Play,
                                        QColor(QStringLiteral("#141418"))));
    playBtn_->setToolTip(playing ? tr("Пауза") : tr("Играть"));
}

void FullscreenWindow::refreshTime(qint64 shownMs) {
    elapsedLabel_->setText(formatMs(shownMs));
    durationLabel_->setText(formatMs(engine_.durationMs()));
}

void FullscreenWindow::refreshRepeatButton() {
    const QColor normal(255, 255, 255);
    const QColor checkedColor(255, 255, 255);
    switch (playlist_.repeat()) {
    case Playlist::Repeat::Off:
        repeatBtn_->setChecked(false);
        repeatBtn_->setIcon(
            makeTransportIcon(TransportIcon::Repeat, normal, checkedColor));
        repeatBtn_->setToolTip(tr("Повтор: выкл"));
        break;
    case Playlist::Repeat::Track:
        repeatBtn_->setChecked(true);
        repeatBtn_->setIcon(
            makeTransportIcon(TransportIcon::RepeatOne, normal, checkedColor));
        repeatBtn_->setToolTip(tr("Повтор: трек"));
        break;
    case Playlist::Repeat::Playlist:
        repeatBtn_->setChecked(true);
        repeatBtn_->setIcon(
            makeTransportIcon(TransportIcon::Repeat, normal, checkedColor));
        repeatBtn_->setToolTip(tr("Повтор: список"));
        break;
    }
}

void FullscreenWindow::refreshVolumeUi(int value) {
    const QSignalBlocker sliderBlocker(volumeSlider_);
    const QSignalBlocker muteBlocker(muteBtn_);
    volumeSlider_->setValue(value);
    const bool muted = (value <= 0);
    muted_ = muted;
    if (!muted) volumeBeforeMute_ = value;
    muteBtn_->setChecked(muted);
    muteBtn_->setIcon(makeTransportIcon(
        muted ? TransportIcon::VolumeMuted : TransportIcon::Volume,
        QColor(255, 255, 255)));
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
    if (backdrop_.tick(bgClock_.restart() / 1000.0, engine_.isPlaying(), true)) {
        update();
    }
}

void FullscreenWindow::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    backdrop_.paint(painter, rect(), event->rect());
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
