#pragma once

#include "gui/AdaptiveBackdrop.hpp"

#include <QElapsedTimer>
#include <QWidget>

class AudioEngine;
class Playlist;
class QCloseEvent;
class QEvent;
class QHideEvent;
class QKeyEvent;
class QLabel;
class QPaintEvent;
class QShowEvent;
class QSlider;
class QTimer;
class QToolButton;

class MiniPlayerWindow : public QWidget {
    Q_OBJECT
public:
    MiniPlayerWindow(AudioEngine& engine, Playlist& playlist,
                     QWidget* parent = nullptr);

signals:
    void prevRequested();
    void nextRequested();
    void expandRequested();

protected:
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void refreshTrack();
    void refreshState(bool playing);
    void refreshIcons();
    void refreshTime(qint64 shownMs);
    void retranslateUi();
    void syncAdaptiveThemeState();

    AudioEngine& engine_;
    Playlist& playlist_;

    QLabel* coverLabel_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QLabel* artistLabel_ = nullptr;
    QLabel* timeLabel_ = nullptr;
    QSlider* seekSlider_ = nullptr;
    QToolButton* prevBtn_ = nullptr;
    QToolButton* playBtn_ = nullptr;
    QToolButton* nextBtn_ = nullptr;
    QToolButton* expandBtn_ = nullptr;
    bool seeking_ = false;

    AdaptiveBackdrop adaptiveBackdrop_{true};
    QTimer* adaptiveBgTimer_ = nullptr;
    QElapsedTimer adaptiveBgClock_;
};
