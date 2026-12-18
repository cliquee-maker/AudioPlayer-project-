#include "gui/ControlPanel.hpp"

#include "audio/AudioEngine.hpp"
#include "gui/ClickableSlider.hpp"
#include "gui/TransportIcons.hpp"
#include "gui/VolumeDial.hpp"
#include "library/Playlist.hpp"
#include "library/Track.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPalette>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QString formatMs(qint64 ms) {
    const qint64 total = ms / 1000;
    return QStringLiteral("%1:%2")
        .arg(total / 60, 2, 10, QLatin1Char('0'))
        .arg(total % 60, 2, 10, QLatin1Char('0'));
}

}  // namespace

ControlPanel::ControlPanel(AudioEngine& engine, Playlist& playlist, QWidget* parent,
                           QWidget* visualizer)
    : QWidget(parent), engine_(engine), playlist_(playlist) {
    auto setupIconButton = [](QToolButton* button, const QString& objectName) {
        button->setObjectName(objectName);
        button->setProperty("transportStyle", QStringLiteral("icon"));
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setAutoRaise(true);
    };

    prevBtn_ = new QToolButton(this);
    setupIconButton(prevBtn_, QStringLiteral("prevButton"));
    prevBtn_->setToolTip(tr("Предыдущий трек"));

    playBtn_ = new QToolButton(this);
    setupIconButton(playBtn_, QStringLiteral("playButton"));

    stopBtn_ = new QToolButton(this);
    setupIconButton(stopBtn_, QStringLiteral("stopButton"));
    stopBtn_->setToolTip(tr("Стоп"));

    nextBtn_ = new QToolButton(this);
    setupIconButton(nextBtn_, QStringLiteral("nextButton"));
    nextBtn_->setToolTip(tr("Следующий трек"));

    repeatBtn_ = new QToolButton(this);
    setupIconButton(repeatBtn_, QStringLiteral("repeatButton"));
    repeatBtn_->setCheckable(true);
    repeatBtn_->setToolTip(tr("Повтор: выкл"));

    effectBtn_ = new QToolButton(this);
    setupIconButton(effectBtn_, QStringLiteral("effectButton"));
    effectBtn_->setToolTip(tr("Эффект: Полосы"));

    shuffleBtn_ = new QToolButton(this);
    setupIconButton(shuffleBtn_, QStringLiteral("shuffleButton"));
    shuffleBtn_->setCheckable(true);
    shuffleBtn_->setToolTip(tr("Перемешать"));

    // Верхний ряд: назад, крупная play/pause, вперёд.
    // Нижний ряд: перемешать, стоп, эффект, повтор (shuffle под prev, repeat под next).
    const QSize navSize(38, 38);
    const QSize playSize(52, 52);
    const QSize modeSize(36, 36);
    prevBtn_->setFixedSize(navSize);
    nextBtn_->setFixedSize(navSize);
    stopBtn_->setFixedSize(modeSize);
    repeatBtn_->setFixedSize(modeSize);
    effectBtn_->setFixedSize(modeSize);
    shuffleBtn_->setFixedSize(modeSize);
    playBtn_->setFixedSize(playSize);

    const QSize smallIcon(18, 18);
    const QSize navIcon(20, 20);
    const QSize playIcon(26, 26);
    shuffleBtn_->setIconSize(smallIcon);
    repeatBtn_->setIconSize(smallIcon);
    effectBtn_->setIconSize(smallIcon);
    stopBtn_->setIconSize(smallIcon);
    prevBtn_->setIconSize(navIcon);
    nextBtn_->setIconSize(navIcon);
    playBtn_->setIconSize(playIcon);

    seekSlider_ = new ClickableSlider(Qt::Horizontal, this);
    seekSlider_->setObjectName(QStringLiteral("seekSlider"));
    seekSlider_->setRange(0, 0);

    timeLabel_ = new QLabel(QStringLiteral("00:00 / 00:00"), this);
    timeLabel_->setMinimumWidth(110);

    volumeDial_ = new VolumeDial(this);
    volumeDial_->setRange(0, 100);
    volumeDial_->setValue(static_cast<int>(engine_.volume()));
    volumeDial_->setFixedSize(volumeDial_->sizeHint());

    volumeSlider_ = new ClickableSlider(Qt::Horizontal, this);
    volumeSlider_->setObjectName(QStringLiteral("volumeSlider"));
    volumeSlider_->setRange(0, 100);
    volumeSlider_->setValue(static_cast<int>(engine_.volume()));
    volumeSlider_->setFixedWidth(140);

    volumeIcon_ = new QLabel(this);
    volumeIcon_->setObjectName(QStringLiteral("volumeIcon"));
    volumeIcon_->setAccessibleName(tr("Громкость"));
    volumeIcon_->setAlignment(Qt::AlignCenter);
    volumeIcon_->setFixedSize(28, 28);
    volumeIcon_->setCursor(Qt::PointingHandCursor);
    volumeIcon_->installEventFilter(this);

    auto* playbackButtons = new QVBoxLayout;
    playbackButtons->setSpacing(4);
    playbackButtons->addStretch(1);

    auto* transportRow = new QHBoxLayout;
    transportRow->setSpacing(14);
    transportRow->addStretch(1);
    transportRow->addWidget(prevBtn_);
    transportRow->addWidget(playBtn_);
    transportRow->addWidget(nextBtn_);
    transportRow->addStretch(1);

    auto* modeRow = new QHBoxLayout;
    modeRow->setSpacing(4);
    modeRow->addStretch(1);
    modeRow->addWidget(shuffleBtn_);
    modeRow->addWidget(stopBtn_);
    modeRow->addWidget(effectBtn_);
    modeRow->addWidget(repeatBtn_);
    modeRow->addStretch(1);

    playbackButtons->addLayout(transportRow);
    playbackButtons->addLayout(modeRow);
    playbackButtons->addStretch(1);

    auto* seekRow = new QHBoxLayout;
    seekRow->setSpacing(6);
    seekRow->addWidget(seekSlider_, 1);
    seekRow->addWidget(timeLabel_);

    auto* center = new QVBoxLayout;
    center->setSpacing(4);
    center->addLayout(seekRow);
    if (visualizer != nullptr) {
        center->addWidget(visualizer, 1);
    } else {
        center->addStretch(1);
    }

    volumeLabel_ = new QLabel(tr("Громкость"), this);
    volumeLabel_->setAlignment(Qt::AlignCenter);

    // Обычный ползунок громкости с иконкой колонки слева.
    const int sliderRowWidth = volumeIcon_->width() + 6 + volumeSlider_->width();
    volumeSliderRow_ = new QWidget(this);
    volumeSliderRow_->setObjectName(QStringLiteral("volumeSliderRow"));
    volumeSliderRow_->setFixedSize(sliderRowWidth, qMax(volumeIcon_->height(), 28));
    auto* sliderRowLayout = new QHBoxLayout(volumeSliderRow_);
    sliderRowLayout->setContentsMargins(0, 0, 0, 0);
    sliderRowLayout->setSpacing(6);
    sliderRowLayout->addWidget(volumeIcon_, 0, Qt::AlignVCenter);
    sliderRowLayout->addWidget(volumeSlider_, 1, Qt::AlignVCenter);

    // Высота области фиксирована по размеру ручки, чтобы нижняя панель
    // не «прыгала» при переключении вида регулятора.
    auto* volumeContent = new QWidget(this);
    volumeContent->setFixedSize(qMax(volumeDial_->width(), sliderRowWidth),
                                volumeDial_->height());
    auto* volumeContentLayout = new QVBoxLayout(volumeContent);
    volumeContentLayout->setContentsMargins(0, 0, 0, 0);
    volumeContentLayout->setSpacing(0);
    volumeContentLayout->addStretch(1);
    volumeContentLayout->addWidget(volumeDial_, 0, Qt::AlignHCenter);
    volumeContentLayout->addWidget(volumeSliderRow_, 0, Qt::AlignHCenter);
    volumeContentLayout->addStretch(1);

    auto* volumeBox = new QVBoxLayout;
    volumeBox->setSpacing(4);
    volumeBox->addWidget(volumeLabel_);
    volumeBox->addWidget(volumeContent, 0, Qt::AlignHCenter);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(10);
    layout->addLayout(playbackButtons, 0);
    layout->addLayout(center, 1);
    layout->addLayout(volumeBox, 0);

    connect(prevBtn_, &QToolButton::clicked, this, &ControlPanel::prev);
    connect(nextBtn_, &QToolButton::clicked, this, &ControlPanel::next);
    connect(playBtn_, &QToolButton::clicked, this, [this] {
        if (engine_.isPlaying()) {
            engine_.pause();
        } else {
            engine_.play();
        }
    });
    connect(stopBtn_, &QToolButton::clicked, &engine_, &AudioEngine::stop);

    connect(seekSlider_, &QSlider::sliderMoved, this, &ControlPanel::onSeekMoved);
    connect(seekSlider_, &QSlider::sliderReleased, this, &ControlPanel::onSeekReleased);
    if (auto* clickableSeek = qobject_cast<ClickableSlider*>(seekSlider_)) {
        connect(clickableSeek, &ClickableSlider::clickedValue, this, [this](int ms) {
            refreshTimeLabel(ms);
            engine_.seek(ms);
        });
    }
    connect(volumeDial_, &VolumeDial::valueChanged, this,
            &ControlPanel::onVolumeChanged);
    connect(volumeSlider_, &QSlider::valueChanged, this,
            &ControlPanel::onVolumeChanged);
    onVolumeChanged(volumeDial_->value());
    setVolumeControlStyle(false);  // по умолчанию — обычный ползунок

    connect(repeatBtn_, &QToolButton::clicked, this, &ControlPanel::onRepeatClicked);
    connect(effectBtn_, &QToolButton::clicked, this,
            &ControlPanel::nextEffectRequested);
    connect(shuffleBtn_, &QToolButton::toggled, this,
            [this](bool on) { playlist_.setShuffle(on); });

    // История prev() в shuffle: после любой перестройки порядка прежние
    // индексы неприменимы, поэтому changed её очищает.
    connect(&playlist_, &Playlist::changed, this, [this] {
        history_.clear();
        lastIndex_ = playlist_.currentIndex();
        const QSignalBlocker blocker(shuffleBtn_);
        shuffleBtn_->setChecked(playlist_.shuffle());
    });
    connect(&playlist_, &Playlist::repeatChanged, this,
            &ControlPanel::refreshRepeatButton);
    connect(&playlist_, &Playlist::currentChanged, this, [this](int index) {
        if (navigatingHistory_) return;
        if (playlist_.shuffle() && lastIndex_ >= 0 && index != lastIndex_) {
            history_.append(lastIndex_);
        }
        lastIndex_ = index;
    });
    lastIndex_ = playlist_.currentIndex();

    connect(&engine_, &AudioEngine::positionChanged, this, &ControlPanel::onPositionChanged);
    connect(&engine_, &AudioEngine::durationChanged, this, &ControlPanel::onDurationChanged);
    connect(&engine_, &AudioEngine::stateChanged, this, &ControlPanel::onStateChanged);
    connect(&engine_, &AudioEngine::volumeChanged, this, [this](float volume) {
        const int intVol = qRound(volume);
        const QSignalBlocker dialBlocker(volumeDial_);
        const QSignalBlocker sliderBlocker(volumeSlider_);
        volumeDial_->setValue(intVol);
        volumeSlider_->setValue(intVol);
        updateMuteState(intVol);
        const QString tip = tr("Громкость: %1%").arg(intVol);
        volumeDial_->setToolTip(tip);
        volumeSlider_->setToolTip(tip);
        volumeIcon_->setToolTip(tip);
        refreshVolumeIcon();
    });
    connect(&engine_, &AudioEngine::mediaFinished, this, &ControlPanel::handleMediaFinished);

    refreshIcons();
    refreshTimeLabel(0);

    // Фиксируем высоту всей нижней панели, чтобы она не менялась
    // при переключении между ручкой и ползунком.
    layout->activate();
    setFixedHeight(sizeHint().height());
}

bool ControlPanel::eventFilter(QObject* watched, QEvent* event) {
    if (watched == volumeIcon_ && event->type() == QEvent::MouseButtonRelease) {
        const auto* mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::LeftButton &&
            volumeIcon_->rect().contains(mouseEvent->position().toPoint())) {
            setMuted(!muted_);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ControlPanel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        volumeLabel_->setText(tr("Громкость"));
        volumeIcon_->setAccessibleName(tr("Громкость"));
        prevBtn_->setToolTip(tr("Предыдущий трек"));
        stopBtn_->setToolTip(tr("Стоп"));
        nextBtn_->setToolTip(tr("Следующий трек"));
        shuffleBtn_->setToolTip(tr("Перемешать"));
        refreshRepeatButton();
        const QString tip = tr("Громкость: %1%").arg(volumeDial_->value());
        volumeDial_->setToolTip(tip);
        volumeSlider_->setToolTip(tip);
        volumeIcon_->setToolTip(tip);
    } else if (event->type() == QEvent::PaletteChange ||
               event->type() == QEvent::StyleChange) {
        refreshIcons();
    }
    QWidget::changeEvent(event);
}

void ControlPanel::setVolumeControlStyle(bool useDial) {
    volumeDial_->setVisible(useDial);
    volumeSliderRow_->setVisible(!useDial);
    volumeSlider_->setVisible(!useDial);
    volumeIcon_->setVisible(!useDial);
}

void ControlPanel::next() {
    const int size = playlist_.size();
    if (size == 0) return;
    // Порядок shuffle уже хранится в Playlist: случайно выбирать индекс повторно
    // нельзя, иначе воспроизведение расходится с отображаемой очередью.
    playlist_.setCurrentIndex((playlist_.currentIndex() + 1) % size);
}

void ControlPanel::prev() {
    const int size = playlist_.size();
    if (size == 0) return;

    int target = -1;
    navigatingHistory_ = true;
    if (playlist_.shuffle() && !history_.isEmpty()) {
        target = history_.takeLast();
    } else {
        int index = playlist_.currentIndex();
        if (index < 0) index = size - 1;
        target = (index - 1 + size) % size;
    }
    playlist_.setCurrentIndex(target);
    navigatingHistory_ = false;
    // prev() историю не пополняет — иначе кнопка ходила бы по кругу.
    lastIndex_ = target;
}

void ControlPanel::handleMediaFinished() {
    const int size = playlist_.size();
    if (size == 0) return;
    if (playlist_.repeat() == Playlist::Repeat::Track) {
        engine_.seek(0);
        engine_.play();
        return;
    }
    // Ручной next() по-прежнему заворачивает список; автопереход — нет.
    const bool stopAtEnd = playlist_.repeat() != Playlist::Repeat::Playlist &&
                           (size == 1 || playlist_.currentIndex() == size - 1);
    if (stopAtEnd) {
        engine_.stop();
        return;
    }
    const int before = playlist_.currentIndex();
    next();
    if (playlist_.currentIndex() == before) engine_.seek(0);
    engine_.play();
}

void ControlPanel::onStateChanged(bool playing) {
    refreshPlayButton(playing);
}

void ControlPanel::onPositionChanged(qint64 ms) {
    if (!seekSlider_->isSliderDown()) seekSlider_->setValue(static_cast<int>(ms));
    refreshTimeLabel(seekSlider_->isSliderDown() ? seekSlider_->value() : ms);
}

void ControlPanel::onDurationChanged(qint64 ms) {
    seekSlider_->setRange(0, static_cast<int>(ms));
    refreshTimeLabel(seekSlider_->value());
}

void ControlPanel::onSeekMoved(int ms) {
    refreshTimeLabel(ms);
}

void ControlPanel::onSeekReleased() {
    engine_.seek(seekSlider_->value());
}

void ControlPanel::onVolumeChanged(int value) {
    const QSignalBlocker dialBlocker(volumeDial_);
    const QSignalBlocker sliderBlocker(volumeSlider_);
    volumeDial_->setValue(value);
    volumeSlider_->setValue(value);
    updateMuteState(value);
    engine_.setVolume(static_cast<float>(value));

    const QString tip = tr("Громкость: %1%").arg(value);
    volumeDial_->setToolTip(tip);
    volumeSlider_->setToolTip(tip);
    volumeIcon_->setToolTip(tip);
    refreshVolumeIcon();
}

void ControlPanel::updateMuteState(int value) {
    if (value > 0) volumeBeforeMute_ = value;
    const bool muted = value <= 0;
    if (muted_ == muted) return;
    muted_ = muted;
    emit mutedChanged(muted_);
}

void ControlPanel::onRepeatClicked() {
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
}

void ControlPanel::setEffectName(const QString& name) {
    effectBtn_->setToolTip(tr("Эффект: %1").arg(name));
}

void ControlPanel::setMuted(bool muted) {
    if (muted == muted_) return;
    if (muted) {
        const int current = volumeDial_->value();
        if (current > 0) volumeBeforeMute_ = current;
        if (volumeBeforeMute_ <= 0) volumeBeforeMute_ = 100;
        onVolumeChanged(0);
    } else {
        onVolumeChanged(volumeBeforeMute_ > 0 ? volumeBeforeMute_ : 100);
    }
}

void ControlPanel::refreshIcons() {
    const QColor normal = palette().color(QPalette::ButtonText);
    const QColor checked = palette().color(QPalette::Highlight);
    prevBtn_->setIcon(makeTransportIcon(TransportIcon::Previous, normal, checked));
    stopBtn_->setIcon(makeTransportIcon(TransportIcon::Stop, normal, checked));
    nextBtn_->setIcon(makeTransportIcon(TransportIcon::Next, normal, checked));
    shuffleBtn_->setIcon(makeTransportIcon(TransportIcon::Shuffle, normal, checked));
    effectBtn_->setIcon(makeTransportIcon(TransportIcon::Effect, normal, checked));
    refreshPlayButton(engine_.isPlaying());
    refreshRepeatButton();
    refreshVolumeIcon();
}

void ControlPanel::refreshVolumeIcon() {
    if (volumeIcon_ == nullptr) return;
    const bool muted = volumeSlider_ != nullptr && volumeSlider_->value() <= 0;
    QColor color = palette().color(QPalette::ButtonText);
    color.setAlpha(190);
    const QIcon icon = makeTransportIcon(
        muted ? TransportIcon::VolumeMuted : TransportIcon::Volume, color);
    volumeIcon_->setPixmap(icon.pixmap(QSize(26, 26)));
}

void ControlPanel::refreshPlayButton(bool playing) {
    playBtn_->setIcon(makeTransportIcon(playing ? TransportIcon::Pause
                                                : TransportIcon::Play,
                                        transportPlayIconColor(palette())));
    playBtn_->setToolTip(playing ? tr("Пауза") : tr("Играть"));
}

void ControlPanel::refreshRepeatButton() {
    const QColor normal = palette().color(QPalette::ButtonText);
    const QColor checked = palette().color(QPalette::Highlight);
    switch (playlist_.repeat()) {
    case Playlist::Repeat::Off:
        repeatBtn_->setChecked(false);
        repeatBtn_->setIcon(makeTransportIcon(TransportIcon::Repeat, normal, checked));
        repeatBtn_->setToolTip(tr("Повтор: выкл"));
        break;
    case Playlist::Repeat::Track:
        repeatBtn_->setChecked(true);
        repeatBtn_->setIcon(makeTransportIcon(TransportIcon::RepeatOne, normal, checked));
        repeatBtn_->setToolTip(tr("Повтор: трек"));
        break;
    case Playlist::Repeat::Playlist:
        repeatBtn_->setChecked(true);
        repeatBtn_->setIcon(makeTransportIcon(TransportIcon::Repeat, normal, checked));
        repeatBtn_->setToolTip(tr("Повтор: список"));
        break;
    }
}

void ControlPanel::refreshTimeLabel(qint64 shownMs) {
    timeLabel_->setText(formatMs(shownMs) + QStringLiteral(" / ") +
                        formatMs(engine_.durationMs()));
}
