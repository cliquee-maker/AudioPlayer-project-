#pragma once

#include "lyrics/LrcParser.hpp"
#include "lyrics/LyricsTypes.hpp"

#include <QVector>
#include <QWidget>

class QEvent;
class QListWidget;
class QStackedWidget;
class QTextEdit;

// Правая область: текст текущей песни (LRCLIB), включая синхронизированный LRC.
class LyricsPanel : public QWidget {
    Q_OBJECT
public:
    explicit LyricsPanel(QWidget* parent = nullptr);

    void showLoading();
    void showLyrics(const LyricsResult& result);
    void clear();

    // Смещение синхронизации: >0 — строки подсвечиваются раньше, <0 — позже.
    void setSyncOffsetMs(qint64 offsetMs);
    qint64 syncOffsetMs() const;

public slots:
    void setPositionMs(qint64 positionMs);

signals:
    void collapseRequested();
    void seekRequested(qint64 positionMs);
    void syncOffsetAdjustRequested(qint64 deltaMs);
    void syncOffsetResetRequested();

protected:
    void changeEvent(QEvent* event) override;

private:
    enum class State { Empty, Loading, Result };

    void updateDisplay();
    void applyLineStyle(int index, bool active);

    QStackedWidget* stack_ = nullptr;
    QTextEdit* text_ = nullptr;
    QListWidget* syncedList_ = nullptr;
    State state_ = State::Empty;
    LyricsResult lastResult_;
    QVector<LrcLine> syncedLines_;
    int activeLine_ = -1;
    qint64 lastPositionMs_ = 0;
    qint64 syncOffsetMs_ = 0;
};
