#pragma once

#include <QList>
#include <QWidget>

class AudioEngine;
class Playlist;
class QEvent;
class QLabel;
class QSlider;
class QToolButton;
class VolumeDial;

class ControlPanel : public QWidget {
    Q_OBJECT
public:
    ControlPanel(AudioEngine& engine, Playlist& playlist, QWidget* parent = nullptr,
                 QWidget* visualizer = nullptr);

    void setVolumeControlStyle(bool useDial);
    bool isMuted() const { return muted_; }

public slots:
    void next();
    void prev();
    void handleMediaFinished();
    void setEffectName(const QString& name);
    void setMuted(bool muted);

signals:
    void nextEffectRequested();
    void mutedChanged(bool muted);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;

private slots:
    void onStateChanged(bool playing);
    void onPositionChanged(qint64 ms);
    void onDurationChanged(qint64 ms);
    void onSeekMoved(int ms);
    void onSeekReleased();
    void onRepeatClicked();
    void onVolumeChanged(int value);

private:
    void refreshRepeatButton();
    void refreshIcons();
    void refreshVolumeIcon();
    void refreshPlayButton(bool playing);
    void refreshTimeLabel(qint64 shownMs);
    void updateMuteState(int value);

    AudioEngine& engine_;
    Playlist& playlist_;

    QToolButton* prevBtn_;
    QToolButton* playBtn_;
    QToolButton* stopBtn_;
    QToolButton* nextBtn_;
    QToolButton* repeatBtn_;
    QToolButton* effectBtn_;
    QToolButton* shuffleBtn_;
    QSlider* seekSlider_;
    VolumeDial* volumeDial_;
    QSlider* volumeSlider_;
    QLabel* volumeIcon_;
    QWidget* volumeSliderRow_;
    QLabel* volumeLabel_;
    QLabel* timeLabel_;
    bool muted_ = false;
    int volumeBeforeMute_ = 100;

    // История предыдущих треков в shuffle: индексы до текущего нажатия prev().
    QList<int> history_;
    int lastIndex_ = -1;
    bool navigatingHistory_ = false;
};
