#pragma once

#include <QWidget>

class AudioEngine;
class Playlist;
class QCloseEvent;
class QEvent;
class QKeyEvent;
class QLabel;
class QSlider;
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

private:
    void refreshTrack();
    void refreshState(bool playing);
    void refreshTime(qint64 shownMs);
    void retranslateUi();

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
};
