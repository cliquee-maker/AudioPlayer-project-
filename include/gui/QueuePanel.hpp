#pragma once

#include <QWidget>

class Playlist;
class QContextMenuEvent;
class QEvent;
class QLabel;
class QListWidget;
class QPoint;
class QToolButton;

// Вкладка «Очередь»: редактируемое представление активного Playlist.
// Своего контейнера треков нет — все операции идут через Playlist.
class QueuePanel : public QWidget {
    Q_OBJECT
public:
    explicit QueuePanel(Playlist& playlist, QWidget* parent = nullptr);

signals:
    void collapseRequested();
    void playRequested(int index);

protected:
    void contextMenuEvent(QContextMenuEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void showCollapseMenu(const QPoint& globalPos);
    void refresh();
    void updateButtons();

    Playlist& playlist_;
    QListWidget* list_;
    QLabel* emptyLabel_;
    QToolButton* upButton_;
    QToolButton* downButton_;
    QToolButton* removeButton_;
};
