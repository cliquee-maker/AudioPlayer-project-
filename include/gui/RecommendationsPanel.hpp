#pragma once

#include <QString>
#include <QWidget>

#include <functional>

class LibraryModel;
class PlaylistStore;
class QEvent;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QStackedWidget;
class QTableView;
class QTextEdit;

// Область «Рекомендации»: обзор карточек рекомендательных папок + API-блок
// и страница выбранной папки со списком треков в стиле каталога.
class RecommendationsPanel : public QWidget {
    Q_OBJECT
public:
    explicit RecommendationsPanel(PlaylistStore& store, QWidget* parent = nullptr);

    void setApiText(const QString& text);

signals:
    void backRequested();
    void playRequested(const QString& name);
    void trackPlayRequested(const QString& name, int trackIndex);
    void trackQueueRequested(const QString& name, int trackIndex);
    void apiRefreshRequested();

protected:
    void changeEvent(QEvent* event) override;

private:
    void refresh();
    void openFolder(const QString& name);
    void showOverview();
    void refreshTracks();

    PlaylistStore& store_;
    QString openedName_;
    QStackedWidget* pages_;
    QWidget* overviewPage_;
    QWidget* folderPage_;
    QHBoxLayout* cards_;
    QTextEdit* apiText_;
    QLabel* folderTitle_;
    QLabel* folderCount_;
    QPushButton* playButton_;
    LibraryModel* model_;
    QTableView* view_;
    QLabel* emptyLabel_;
    bool hasCustomApiText_ = false;
    std::function<void()> retranslateUi_;
};
