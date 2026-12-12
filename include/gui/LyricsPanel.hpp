#pragma once

#include "lyrics/LyricsTypes.hpp"

#include <QWidget>

class QEvent;
class QTextEdit;

// Правая область: текст текущей песни (LRCLIB).
class LyricsPanel : public QWidget {
    Q_OBJECT
public:
    explicit LyricsPanel(QWidget* parent = nullptr);

    void showLoading();
    void showLyrics(const LyricsResult& result);
    void clear();

signals:
    void collapseRequested();

protected:
    void changeEvent(QEvent* event) override;

private:
    enum class State { Empty, Loading, Result };

    void updateDisplay();

    QTextEdit* text_;
    State state_ = State::Empty;
    LyricsResult lastResult_;
};
