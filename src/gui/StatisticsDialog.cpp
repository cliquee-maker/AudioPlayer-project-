#include "gui/StatisticsDialog.hpp"

#include "library/MusicLibrary.hpp"
#include "library/Track.hpp"

#include <QEvent>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kTopCount = 5;

QListWidget* createStatList(QWidget* parent, const char* objectName) {
    auto* list = new QListWidget(parent);
    list->setObjectName(QLatin1String(objectName));
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setFocusPolicy(Qt::NoFocus);
    list->setAlternatingRowColors(true);
    list->setWordWrap(true);
    return list;
}

}  // namespace

StatisticsDialog::StatisticsDialog(const ListeningStats& stats,
                                   const MusicLibrary& library, QWidget* parent)
    : QDialog(parent), stats_(stats), library_(library) {
    setObjectName(QStringLiteral("statisticsDialog"));
    setMinimumSize(620, 460);
    setModal(true);

    auto* layout = new QVBoxLayout(this);
    tabs_ = new QTabWidget(this);
    tabs_->setObjectName(QStringLiteral("statisticsTabs"));
    layout->addWidget(tabs_);

    createPage(ListeningStats::Period::Last7Days, QStringLiteral("statisticsWeekPage"));
    createPage(ListeningStats::Period::Last30Days, QStringLiteral("statisticsMonthPage"));
    createPage(ListeningStats::Period::ThisYear, QStringLiteral("statisticsYearPage"));

    connect(&stats_, &ListeningStats::statsChanged, this, &StatisticsDialog::refresh);

    retranslateUi();
    refresh();
}

void StatisticsDialog::createPage(ListeningStats::Period period,
                                  const QString& pageName) {
    PeriodPage entry;
    entry.period = period;
    entry.page = new QWidget(tabs_);
    entry.page->setObjectName(pageName);

    auto* pageLayout = new QVBoxLayout(entry.page);

    entry.totalTimeLabel = new QLabel(entry.page);
    entry.totalTimeLabel->setObjectName(QStringLiteral("statsTotalTimeLabel"));
    QFont totalFont = entry.totalTimeLabel->font();
    totalFont.setBold(true);
    if (totalFont.pointSizeF() > 0.0) {
        totalFont.setPointSizeF(totalFont.pointSizeF() * 1.35);
    }
    entry.totalTimeLabel->setFont(totalFont);
    pageLayout->addWidget(entry.totalTimeLabel);

    auto* columns = new QHBoxLayout;

    auto* tracksColumn = new QVBoxLayout;
    entry.tracksHeader = new QLabel(entry.page);
    entry.tracksHeader->setObjectName(QStringLiteral("statsTopTracksHeader"));
    entry.tracksList = createStatList(entry.page, "statsTopTracksList");
    tracksColumn->addWidget(entry.tracksHeader);
    tracksColumn->addWidget(entry.tracksList, 1);

    auto* artistsColumn = new QVBoxLayout;
    entry.artistsHeader = new QLabel(entry.page);
    entry.artistsHeader->setObjectName(QStringLiteral("statsTopArtistsHeader"));
    entry.artistsList = createStatList(entry.page, "statsTopArtistsList");
    artistsColumn->addWidget(entry.artistsHeader);
    artistsColumn->addWidget(entry.artistsList, 1);

    columns->addLayout(tracksColumn, 1);
    columns->addLayout(artistsColumn, 1);
    pageLayout->addLayout(columns, 1);

    tabs_->addTab(entry.page, QString());
    pages_.append(entry);
}

void StatisticsDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
        refresh();
    }
    QDialog::changeEvent(event);
}

void StatisticsDialog::retranslateUi() {
    setWindowTitle(tr("Статистика"));
    if (tabs_ == nullptr || pages_.size() != 3) return;

    tabs_->setTabText(0, tr("Неделя"));
    tabs_->setTabText(1, tr("Месяц"));
    tabs_->setTabText(2, tr("Год"));

    for (PeriodPage& page : pages_) {
        page.tracksHeader->setText(tr("Топ-5 треков"));
        page.artistsHeader->setText(tr("Топ-5 исполнителей"));
    }
}

void StatisticsDialog::refresh() {
    for (PeriodPage& page : pages_) {
        refreshPage(page);
    }
}

void StatisticsDialog::refreshPage(PeriodPage& page) {
    const qint64 totalMs = stats_.totalListeningMs(page.period);
    page.totalTimeLabel->setText(
        tr("Время прослушивания: %1").arg(formatDuration(totalMs)));

    page.tracksList->clear();
    const QList<ListeningStats::TrackStat> tracks =
        stats_.topTracks(page.period, kTopCount);
    if (tracks.isEmpty()) {
        auto* empty = new QListWidgetItem(
            tr("Пока нет прослушиваний за этот период"), page.tracksList);
        empty->setFlags(Qt::NoItemFlags);
    } else {
        int rank = 1;
        for (const ListeningStats::TrackStat& track : tracks) {
            page.tracksList->addItem(
                QStringLiteral("%1. %2  (%3×, %4)")
                    .arg(rank++)
                    .arg(trackLabel(track.path))
                    .arg(track.playCount)
                    .arg(formatDuration(track.totalMs)));
        }
    }

    page.artistsList->clear();
    const QList<ListeningStats::ArtistStat> artists =
        stats_.topArtists(page.period, kTopCount);
    if (artists.isEmpty()) {
        auto* empty = new QListWidgetItem(
            tr("Пока нет прослушиваний за этот период"), page.artistsList);
        empty->setFlags(Qt::NoItemFlags);
    } else {
        int rank = 1;
        for (const ListeningStats::ArtistStat& artist : artists) {
            page.artistsList->addItem(
                QStringLiteral("%1. %2  (%3×, %4)")
                    .arg(rank++)
                    .arg(artist.artist)
                    .arg(artist.playCount)
                    .arg(formatDuration(artist.totalMs)));
        }
    }
}

QString StatisticsDialog::trackLabel(const std::filesystem::path& path) const {
    const auto displayFileName = [](const std::filesystem::path& file) {
        const std::filesystem::path stem = file.stem();
        if (!stem.empty()) return QString::fromStdString(stem.string());
        return QString::fromStdString(file.filename().string());
    };
    for (const Track& track : library_.tracks()) {
        if (track.path != path) continue;
        QString title = track.title.trimmed();
        if (title.isEmpty()) title = displayFileName(path);
        const QString artist = track.artist.trimmed();
        return artist.isEmpty() ? title : title + QStringLiteral(" — ") + artist;
    }
    return displayFileName(path);
}

QString StatisticsDialog::formatDuration(qint64 ms) const {
    const qint64 totalSec = std::max<qint64>(0, ms) / 1000;
    const qint64 hours = totalSec / 3600;
    const qint64 minutes = (totalSec % 3600) / 60;
    const qint64 seconds = totalSec % 60;
    if (hours > 0) return tr("%1 ч %2 мин").arg(hours).arg(minutes);
    if (minutes > 0) return tr("%1 мин").arg(minutes);
    return tr("%1 с").arg(seconds);
}
