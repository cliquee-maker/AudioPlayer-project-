#pragma once

#include <QWidget>

class PlaylistStore;
class QHBoxLayout;
class QLabel;
class QTextEdit;

// Область «Рекомендации»: карточки рекомендательных плейлистов из хранилища
// и текстовые рекомендации из API. Наполнение папок выполняет отдельный
// алгоритм — панель только показывает реальное содержимое.
class RecommendationsPanel : public QWidget {
    Q_OBJECT
public:
    explicit RecommendationsPanel(PlaylistStore& store, QWidget* parent = nullptr);

signals:
    void backRequested();

private:
    void refresh();

    PlaylistStore& store_;
    QLabel* statusLabel_;
    QTextEdit* apiText_;
    QHBoxLayout* cards_;
};
