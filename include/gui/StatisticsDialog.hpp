#pragma once

// ============================================================================
// StatisticsDialog — окно статистики прослушиваний за период.
//
// Вкладки «Неделя» / «Месяц» / «Год» показывают суммарное время
// прослушивания, топ-5 треков и топ-5 исполнителей. Данные читаются из
// ListeningStats; названия треков подтягиваются из библиотеки по пути.
// ============================================================================

#include "stats/ListeningStats.hpp"

#include <QDialog>
#include <QList>

class QEvent;
class QLabel;
class QListWidget;
class QTabWidget;
class MusicLibrary;

class StatisticsDialog : public QDialog {
    Q_OBJECT
public:
    StatisticsDialog(const ListeningStats& stats, const MusicLibrary& library,
                     QWidget* parent = nullptr);

    void refresh();

protected:
    void changeEvent(QEvent* event) override;

private:
    struct PeriodPage {
        ListeningStats::Period period = ListeningStats::Period::Last7Days;
        QWidget* page = nullptr;
        QLabel* totalTimeLabel = nullptr;
        QLabel* tracksHeader = nullptr;
        QListWidget* tracksList = nullptr;
        QLabel* artistsHeader = nullptr;
        QListWidget* artistsList = nullptr;
    };

    void createPage(ListeningStats::Period period, const QString& pageName);
    void refreshPage(PeriodPage& page);
    void retranslateUi();
    QString trackLabel(const std::filesystem::path& path) const;
    QString formatDuration(qint64 ms) const;

    const ListeningStats& stats_;
    const MusicLibrary& library_;
    QTabWidget* tabs_ = nullptr;
    QList<PeriodPage> pages_;
};
