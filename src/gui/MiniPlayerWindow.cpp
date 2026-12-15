#include "gui/MiniPlayerWindow.hpp"

#include "audio/AudioEngine.hpp"
#include "gui/ClickableSlider.hpp"
#include "gui/ThemeManager.hpp"
#include "gui/TransportIcons.hpp"
#include "library/Playlist.hpp"
#include "library/Track.hpp"

#include <QCloseEvent>
#include <QEvent>
#include <QFont>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QPixmap>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QStyleOption>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QString formatMiniMs(qint64 ms) {
    const qint64 total = ms / 1000;
    return QStringLiteral("%1:%2")
        .arg(total / 60, 2, 10, QLatin1Char('0'))
        .arg(total % 60, 2, 10, QLatin1Char('0'));
}

}  // namespace

MiniPlayerWindow::MiniPlayerWindow(AudioEngine& engine, Playlist& playlist,
                                   QWidget* parent)
    : QWidget(parent, Qt::Tool | Qt::WindowStaysOnTopHint),
      engine_(engine),
      playlist_(playlist) {
    setObjectName(QStringLiteral("miniPlayerWindow"));
    setWindowTitle(QStringLiteral("LOCAL AUDIO PLAYER"));
    setFixedSize(380, 114);

    coverLabel_ = new QLabel(this);
    coverLabel_->setFixedSize(56, 56);
    coverLabel_->setAlignment(Qt::AlignCenter);
    coverLabel_->setStyleSheet(QStringLiteral("border: 1px solid gray; border-radius: 4px;"));

    titleLabel_ = new QLabel(this);
    QFont titleFont = titleLabel_->font();
    titleFont.setBold(true);
    titleLabel_->setFont(titleFont);

    artistLabel_ = new QLabel(this);
    artistLabel_->setStyleSheet(QStringLiteral("color: gray;"));

    expandBtn_ = new QToolButton(this);
    expandBtn_->setObjectName(QStringLiteral("miniExpandButton"));
    expandBtn_->setText(QStringLiteral("⤢"));
    expandBtn_->setFixedSize(28, 28);

    prevBtn_ = new QToolButton(this);
    prevBtn_->setObjectName(QStringLiteral("miniPrevButton"));
    prevBtn_->setProperty("transportStyle", QStringLiteral("icon"));
    prevBtn_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    prevBtn_->setAutoRaise(true);
    prevBtn_->setIconSize(QSize(18, 18));

    playBtn_ = new QToolButton(this);
    playBtn_->setObjectName(QStringLiteral("miniPlayButton"));
    playBtn_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    playBtn_->setIconSize(QSize(16, 16));

    nextBtn_ = new QToolButton(this);
    nextBtn_->setObjectName(QStringLiteral("miniNextButton"));
    nextBtn_->setProperty("transportStyle", QStringLiteral("icon"));
    nextBtn_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    nextBtn_->setAutoRaise(true);
    nextBtn_->setIconSize(QSize(18, 18));

    for (QToolButton* btn : {prevBtn_, playBtn_, nextBtn_}) {
        btn->setFixedSize(30, 30);
    }

    seekSlider_ = new ClickableSlider(Qt::Horizontal, this);
    seekSlider_->setObjectName(QStringLiteral("miniSeekSlider"));
    seekSlider_->setRange(0, static_cast<int>(engine_.durationMs()));
    seekSlider_->setValue(static_cast<int>(engine_.positionMs()));

    timeLabel_ = new QLabel(this);
    timeLabel_->setMinimumWidth(86);

    auto* metaLayout = new QVBoxLayout;
    metaLayout->setSpacing(1);
    metaLayout->addWidget(titleLabel_);
    metaLayout->addWidget(artistLabel_);

    auto* topRow = new QHBoxLayout;
    topRow->setSpacing(8);
    topRow->addWidget(coverLabel_, 0);
    topRow->addLayout(metaLayout, 1);
    topRow->addWidget(expandBtn_, 0, Qt::AlignTop);

    auto* bottomRow = new QHBoxLayout;
    bottomRow->setSpacing(6);
    bottomRow->addWidget(prevBtn_);
    bottomRow->addWidget(playBtn_);
    bottomRow->addWidget(nextBtn_);
    bottomRow->addWidget(seekSlider_, 1);
    bottomRow->addWidget(timeLabel_);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 8);
    root->setSpacing(8);
    root->addLayout(topRow);
    root->addLayout(bottomRow);

    connect(prevBtn_, &QToolButton::clicked, this, &MiniPlayerWindow::prevRequested);
    connect(nextBtn_, &QToolButton::clicked, this, &MiniPlayerWindow::nextRequested);
    connect(expandBtn_, &QToolButton::clicked, this, &MiniPlayerWindow::expandRequested);
    connect(playBtn_, &QToolButton::clicked, this, [this] {
        if (engine_.isPlaying()) {
            engine_.pause();
        } else {
            engine_.play();
        }
    });

    connect(seekSlider_, &QSlider::sliderPressed, this, [this] { seeking_ = true; });
    connect(seekSlider_, &QSlider::sliderMoved, this, [this](int ms) { refreshTime(ms); });
    connect(seekSlider_, &QSlider::sliderReleased, this, [this] {
        seeking_ = false;
        engine_.seek(seekSlider_->value());
    });
    if (auto* clickableSeek = qobject_cast<ClickableSlider*>(seekSlider_)) {
        connect(clickableSeek, &ClickableSlider::clickedValue, this, [this](int ms) {
            refreshTime(ms);
            engine_.seek(ms);
        });
    }

    connect(&engine_, &AudioEngine::stateChanged, this, &MiniPlayerWindow::refreshState);
    connect(&engine_, &AudioEngine::durationChanged, this, [this](qint64 ms) {
        seekSlider_->setRange(0, static_cast<int>(ms));
        refreshTime(engine_.positionMs());
    });
    connect(&engine_, &AudioEngine::positionChanged, this, [this](qint64 ms) {
        if (seeking_) return;
        const QSignalBlocker blocker(seekSlider_);
        seekSlider_->setValue(static_cast<int>(ms));
        refreshTime(ms);
    });
    connect(&playlist_, &Playlist::currentChanged, this, [this](int) { refreshTrack(); });
    connect(&playlist_, &Playlist::changed, this, &MiniPlayerWindow::refreshTrack);

    adaptiveBgTimer_ = new QTimer(this);
    adaptiveBgTimer_->setInterval(33);
    connect(adaptiveBgTimer_, &QTimer::timeout, this, [this] {
        if (!adaptiveBgClock_.isValid()) {
            adaptiveBgClock_.start();
            return;
        }
        if (adaptiveBackdrop_.tick(adaptiveBgClock_.restart() / 1000.0,
                                   engine_.isPlaying(), false)) {
            update();
        }
        if (!adaptiveBackdrop_.isTransitioning()) {
            adaptiveBgTimer_->stop();
        }
    });

    refreshIcons();
    retranslateUi();
    refreshTrack();
    refreshState(engine_.isPlaying());
    refreshTime(engine_.positionMs());
    syncAdaptiveThemeState();
}

void MiniPlayerWindow::closeEvent(QCloseEvent* event) {
    event->ignore();
    hide();
    emit expandRequested();
}

void MiniPlayerWindow::keyPressEvent(QKeyEvent* event) {
    if (event->modifiers() == Qt::NoModifier) {
        if (event->key() == Qt::Key_M || event->key() == Qt::Key_Escape) {
            emit expandRequested();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Space) {
            if (engine_.isPlaying()) {
                engine_.pause();
            } else {
                engine_.play();
            }
            event->accept();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

void MiniPlayerWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    } else if (event->type() == QEvent::StyleChange ||
               event->type() == QEvent::PaletteChange) {
        refreshIcons();
        syncAdaptiveThemeState();
    }
    QWidget::changeEvent(event);
}

void MiniPlayerWindow::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    if (ThemeManager::currentTheme() == QStringLiteral("adaptive")) {
        adaptiveBackdrop_.paint(painter, rect(), event->rect());
        return;
    }
    QStyleOption opt;
    opt.initFrom(this);
    style()->drawPrimitive(QStyle::PE_Widget, &opt, &painter, this);
}

void MiniPlayerWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    syncAdaptiveThemeState();
}

void MiniPlayerWindow::hideEvent(QHideEvent* event) {
    if (adaptiveBgTimer_ != nullptr) adaptiveBgTimer_->stop();
    QWidget::hideEvent(event);
}

void MiniPlayerWindow::syncAdaptiveThemeState() {
    const bool active =
        isVisible() && ThemeManager::currentTheme() == QStringLiteral("adaptive") &&
        adaptiveBackdrop_.isTransitioning();
    if (adaptiveBgTimer_ != nullptr) {
        if (active) {
            adaptiveBgClock_.restart();
            if (!adaptiveBgTimer_->isActive()) adaptiveBgTimer_->start();
        } else {
            adaptiveBgTimer_->stop();
        }
    }
    update();
}

void MiniPlayerWindow::refreshTrack() {
    const bool adaptive = ThemeManager::currentTheme() == QStringLiteral("adaptive");
    const Track* track = playlist_.current();
    if (track == nullptr) {
        coverLabel_->setPixmap(QPixmap());
        coverLabel_->setText(QStringLiteral("♪"));
        titleLabel_->setText(tr("—"));
        artistLabel_->clear();
        adaptiveBackdrop_.setImage(QImage(), isVisible() && adaptive);
        if (adaptive) syncAdaptiveThemeState();
        return;
    }

    QImage img;
    if (!track->coverData.isEmpty() && img.loadFromData(track->coverData)) {
        coverLabel_->setText(QString());
        coverLabel_->setPixmap(
            QPixmap::fromImage(img).scaled(coverLabel_->size(),
                                           Qt::KeepAspectRatioByExpanding,
                                           Qt::SmoothTransformation));
        adaptiveBackdrop_.setImage(img, isVisible() && adaptive);
    } else {
        coverLabel_->setPixmap(QPixmap());
        coverLabel_->setText(QStringLiteral("♪"));
        adaptiveBackdrop_.setImage(QImage(), isVisible() && adaptive);
    }
    if (adaptive) {
        syncAdaptiveThemeState();
    }

    QString title = track->title;
    if (title.isEmpty()) {
        title = QString::fromStdString(track->path.filename().string());
    }
    titleLabel_->setText(titleLabel_->fontMetrics().elidedText(
        title, Qt::ElideRight, 240));
    artistLabel_->setText(artistLabel_->fontMetrics().elidedText(
        track->artist, Qt::ElideRight, 240));
}

void MiniPlayerWindow::refreshState(bool playing) {
    playBtn_->setIcon(makeTransportIcon(playing ? TransportIcon::Pause
                                                : TransportIcon::Play,
                                        transportPlayIconColor(palette())));
    playBtn_->setToolTip(playing ? tr("Пауза") : tr("Играть"));
}

void MiniPlayerWindow::refreshIcons() {
    const QColor normal = palette().color(QPalette::ButtonText);
    const QColor checked = palette().color(QPalette::Highlight);
    prevBtn_->setIcon(makeTransportIcon(TransportIcon::Previous, normal, checked));
    nextBtn_->setIcon(makeTransportIcon(TransportIcon::Next, normal, checked));
    refreshState(engine_.isPlaying());
}

void MiniPlayerWindow::refreshTime(qint64 shownMs) {
    timeLabel_->setText(QStringLiteral("%1 / %2")
                            .arg(formatMiniMs(shownMs),
                                 formatMiniMs(engine_.durationMs())));
}

void MiniPlayerWindow::retranslateUi() {
    prevBtn_->setToolTip(tr("Предыдущий трек"));
    nextBtn_->setToolTip(tr("Следующий трек"));
    expandBtn_->setToolTip(tr("Развернуть окно плеера"));
    if (playlist_.current() == nullptr) {
        titleLabel_->setText(tr("—"));
    }
}
