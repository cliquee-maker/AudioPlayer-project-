#pragma once

#include "gui/AdaptiveBackdrop.hpp"
#include "lyrics/LrcParser.hpp"
#include "lyrics/LyricsTypes.hpp"

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QVector>
#include <QWidget>

class AudioEngine;
class FullscreenCoverWidget;
class Playlist;
class QCloseEvent;
class QEvent;
class QHBoxLayout;
class QHideEvent;
class QKeyEvent;
class QLabel;
class QListWidget;
class QPaintEvent;
class QPropertyAnimation;
class QResizeEvent;
class QShowEvent;
class QSlider;
class QSpacerItem;
class QStackedWidget;
class QTextEdit;
class QTimer;
class QToolButton;

class FullscreenWindow : public QWidget {
    Q_OBJECT
public:
    FullscreenWindow(AudioEngine& engine, Playlist& playlist,
                     QWidget* parent = nullptr);

    void showLyricsLoading();
    void showLyrics(const LyricsResult& result);
    void clearLyrics();

    void setLyricsVisible(bool visible);
    bool isLyricsVisible() const;

    // Смещение синхронизации: >0 — строки подсвечиваются раньше, <0 — позже.
    void setSyncOffsetMs(qint64 offsetMs);
    qint64 syncOffsetMs() const;

    static QVector<QColor> extractAdaptiveColors(const QImage& image);

public slots:
    void setPositionMs(qint64 positionMs);

signals:
    void prevRequested();
    void nextRequested();
    void exitRequested();
    void syncOffsetAdjustRequested(qint64 deltaMs);
    void syncOffsetResetRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    enum class LyricsState { Empty, Loading, Result };

    void setupUi();
    void setupConnections();
    void applyStyleSheet();
    void retranslateUi();

    void refreshTrack();
    void refreshPlaybackState(bool playing);
    void refreshTime(qint64 shownMs);
    void refreshRepeatButton();
    void refreshVolumeUi(int value);
    void updateLyricsDisplay();
    void showLyricsContextMenu(const QPoint& pos);
    void applyLyricsVisibility();
    void updateCoverSize();
    void updateTrackLabels();
    void scrollToActiveLine();
    void tickBackground();
    void setAdaptiveImage(const QImage& image);
    void toggleMute();

    AudioEngine& engine_;
    Playlist& playlist_;

    QHBoxLayout* rootLayout_ = nullptr;
    QSpacerItem* leftSpacer_ = nullptr;
    QSpacerItem* rightSpacer_ = nullptr;
    QWidget* leftColumn_ = nullptr;
    QWidget* lyricsContainer_ = nullptr;

    FullscreenCoverWidget* coverWidget_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QLabel* artistLabel_ = nullptr;

    QToolButton* shuffleBtn_ = nullptr;
    QToolButton* prevBtn_ = nullptr;
    QToolButton* playBtn_ = nullptr;
    QToolButton* nextBtn_ = nullptr;
    QToolButton* repeatBtn_ = nullptr;

    QLabel* elapsedLabel_ = nullptr;
    QSlider* seekSlider_ = nullptr;
    QLabel* durationLabel_ = nullptr;

    QToolButton* lyricsToggleBtn_ = nullptr;
    QToolButton* muteBtn_ = nullptr;
    QSlider* volumeSlider_ = nullptr;
    QToolButton* exitBtn_ = nullptr;

    QStackedWidget* lyricsStack_ = nullptr;
    QListWidget* syncedList_ = nullptr;
    QTextEdit* plainText_ = nullptr;
    QPropertyAnimation* scrollAnim_ = nullptr;

    QTimer* bgTimer_ = nullptr;
    QElapsedTimer bgClock_;
    AdaptiveBackdrop backdrop_{false, true};

    bool lyricsVisible_ = true;
    bool seeking_ = false;
    bool updatingSeek_ = false;
    bool muted_ = false;
    int volumeBeforeMute_ = 100;

    LyricsState lyricsState_ = LyricsState::Empty;
    LyricsResult lastLyricsResult_;
    QVector<LrcLine> syncedLines_;
    int activeLine_ = -1;
    qint64 lastPositionMs_ = 0;
    qint64 syncOffsetMs_ = 0;
    QString rawTitle_;
    QString rawArtist_;
};
