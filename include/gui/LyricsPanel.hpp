#pragma once

#include <QWidget>

struct LyricsResult;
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

private:
    QTextEdit* text_;
};
