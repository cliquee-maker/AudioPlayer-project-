#include "gui/LibraryPanel.hpp"

#include "gui/LibraryModel.hpp"
#include "library/MusicLibrary.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <limits>
#include <vector>

namespace {
constexpr auto kFolderKey = "library/folder";
constexpr auto kViewModeKey = "library/viewMode";
constexpr int kAlbumCoverSize = 168;

struct AlbumGroup {
    QString key;
    QString title;
    QString artist;
    QList<int> rows;
    QByteArray coverData;
};

QPixmap makeAlbumPlaceholder() {
    QPixmap pixmap(kAlbumCoverSize, kAlbumCoverSize);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient gradient(0, 0, kAlbumCoverSize, kAlbumCoverSize);
    gradient.setColorAt(0.0, QColor(45, 75, 135));
    gradient.setColorAt(1.0, QColor(35, 35, 75));
    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    painter.drawRoundedRect(0, 0, kAlbumCoverSize, kAlbumCoverSize, 14, 14);
    const QPointF center(kAlbumCoverSize / 2.0, kAlbumCoverSize / 2.0);
    painter.setBrush(QColor(18, 22, 34));
    painter.drawEllipse(center, kAlbumCoverSize * 0.33, kAlbumCoverSize * 0.33);
    painter.setBrush(QColor(79, 140, 255));
    painter.drawEllipse(center, kAlbumCoverSize * 0.11, kAlbumCoverSize * 0.11);
    painter.setBrush(QColor(157, 93, 255));
    painter.drawEllipse(center, kAlbumCoverSize * 0.035, kAlbumCoverSize * 0.035);
    return pixmap;
}

QPixmap albumCover(const QByteArray& coverData) {
    QPixmap cover;
    if (coverData.isEmpty() || !cover.loadFromData(coverData)) {
        return makeAlbumPlaceholder();
    }
    cover = cover.scaled(kAlbumCoverSize, kAlbumCoverSize, Qt::KeepAspectRatioByExpanding,
                         Qt::SmoothTransformation);
    const int x = (cover.width() - kAlbumCoverSize) / 2;
    const int y = (cover.height() - kAlbumCoverSize) / 2;
    return cover.copy(x, y, kAlbumCoverSize, kAlbumCoverSize);
}

QList<int> rowsFromAlbumItem(const QListWidgetItem* item) {
    QList<int> rows;
    if (item == nullptr) return rows;
    for (const QVariant& value : item->data(Qt::UserRole).toList()) {
        rows.append(value.toInt());
    }
    return rows;
}

// Сортировка альбомов по метаданным: альбом, затем номер трека.
// Qt при Z→A вызывает lessThan с переставленными аргументами, поэтому
// номер трека сравниваем в обратную сторону — внутри альбома он всегда
// остаётся по возрастанию (1, 2, 3, ...).
class AlbumSortProxyModel : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override {
        if (left.column() != 3 || right.column() != 3)
            return QSortFilterProxyModel::lessThan(left, right);

        const bool descending = sortOrder() == Qt::DescendingOrder;

        const int albumCmp = QString::compare(left.data(Qt::DisplayRole).toString(),
                                              right.data(Qt::DisplayRole).toString(),
                                              Qt::CaseInsensitive);
        if (albumCmp != 0) return albumCmp < 0;

        constexpr int kUnknownTrack = std::numeric_limits<int>::max();
        const int leftNumber = left.data(LibraryModel::TrackNumberRole).toInt();
        const int rightNumber = right.data(LibraryModel::TrackNumberRole).toInt();
        const int leftRank = leftNumber == 0 ? kUnknownTrack : leftNumber;
        const int rightRank = rightNumber == 0 ? kUnknownTrack : rightNumber;
        if (leftRank != rightRank) return descending ? leftRank > rightRank : leftRank < rightRank;

        const int artistCmp = QString::compare(
            left.siblingAtColumn(2).data(Qt::DisplayRole).toString(),
            right.siblingAtColumn(2).data(Qt::DisplayRole).toString(), Qt::CaseInsensitive);
        if (artistCmp != 0) return descending ? artistCmp > 0 : artistCmp < 0;

        const int titleCmp = QString::compare(
            left.siblingAtColumn(1).data(Qt::DisplayRole).toString(),
            right.siblingAtColumn(1).data(Qt::DisplayRole).toString(), Qt::CaseInsensitive);
        if (titleCmp != 0) return descending ? titleCmp > 0 : titleCmp < 0;

        return QSortFilterProxyModel::lessThan(left, right);
    }
};
}  // namespace

LibraryPanel::LibraryPanel(MusicLibrary& library, QWidget* parent)
    : QWidget(parent), library_(library) {
    search_ = new QLineEdit(this);
    search_->setPlaceholderText(tr("Поиск по названию…"));
    search_->setClearButtonEnabled(true);

    folderLabel_ = new QLabel(tr("Папка не выбрана"), this);
    folderLabel_->setWordWrap(false);

    viewModeCombo_ = new QComboBox(this);
    viewModeCombo_->setObjectName(QStringLiteral("catalogViewModeCombo"));
    viewModeCombo_->addItem(tr("Все треки"));
    viewModeCombo_->addItem(tr("Альбомы"));
    viewModeCombo_->setToolTip(tr("Вид каталога"));

    auto* top = new QHBoxLayout;
    top->setSpacing(6);
    top->addWidget(search_, 1);
    top->addWidget(viewModeCombo_);

    model_ = new LibraryModel(library_, this);
    proxy_ = new AlbumSortProxyModel(this);
    proxy_->setSourceModel(model_);
    proxy_->setFilterCaseSensitivity(Qt::CaseInsensitive);
    proxy_->setFilterKeyColumn(-1);  // поиск по всем столбцам

    view_ = new QTableView(this);
    view_->setObjectName(QStringLiteral("libraryTracksView"));
    view_->setModel(proxy_);
    view_->setSelectionBehavior(QAbstractItemView::SelectRows);
    view_->setSelectionMode(QAbstractItemView::SingleSelection);
    view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view_->setAlternatingRowColors(true);
    view_->verticalHeader()->setVisible(false);
    view_->verticalHeader()->setDefaultSectionSize(26);
    view_->setIconSize(QSize(20, 20));
    view_->setSortingEnabled(true);
    view_->sortByColumn(3, Qt::AscendingOrder);
    view_->hideColumn(0);  // нумерация съедает ширину — места не хватает на названия

    // # и «Название» — по содержимому/растяжению; исполнитель, альбом и
    // длительность — узкие колонки, чтобы название получало максимум ширины
    auto* header = view_->horizontalHeader();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(1, QHeaderView::Stretch);
    header->setSectionResizeMode(2, QHeaderView::Interactive);
    header->setSectionResizeMode(3, QHeaderView::Interactive);
    header->setSectionResizeMode(4, QHeaderView::Interactive);
    header->resizeSection(2, 110);
    header->resizeSection(3, 100);
    header->resizeSection(4, 64);

    albumsView_ = new QListWidget(this);
    albumsView_->setObjectName(QStringLiteral("libraryAlbumsView"));
    albumsView_->setViewMode(QListView::IconMode);
    albumsView_->setMovement(QListView::Static);
    albumsView_->setResizeMode(QListView::Adjust);
    albumsView_->setIconSize(QSize(kAlbumCoverSize, kAlbumCoverSize));
    albumsView_->setGridSize(QSize(212, 252));
    albumsView_->setSpacing(8);
    albumsView_->setWordWrap(true);
    albumsView_->setSelectionMode(QAbstractItemView::SingleSelection);
    albumsView_->setUniformItemSizes(true);

    viewStack_ = new QStackedWidget(this);
    viewStack_->setObjectName(QStringLiteral("libraryViewStack"));
    viewStack_->addWidget(view_);
    viewStack_->addWidget(albumsView_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);
    layout->addLayout(top);
    layout->addWidget(folderLabel_);
    layout->addWidget(viewStack_, 1);

    connect(search_, &QLineEdit::textChanged, this, [this](const QString& text) {
        proxy_->setFilterFixedString(text);
        filterAlbums(text);
    });
    connect(viewModeCombo_, &QComboBox::currentIndexChanged, this,
            &LibraryPanel::applyViewMode);
    connect(view_, &QAbstractItemView::activated, this, [this](const QModelIndex& index) {
        emit trackActivated(proxy_->mapToSource(index).row());
    });
    connect(albumsView_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        const QList<int> rows = rowsFromAlbumItem(item);
        if (!rows.isEmpty()) emit albumActivated(rows);
    });
    connect(&library_, &MusicLibrary::libraryChanged, this, &LibraryPanel::rebuildAlbums);

    // Пункты контекстного меню работают с той же строкой источника, что и
    // активация: фильтр поиска уже применён прокси-моделью.
    // QAbstractItemView пересылает QContextMenuEvent самому view, поэтому
    // политика и сигнал ставятся на него, а pos остаётся в координатах viewport.
    view_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                const QModelIndex index = view_->indexAt(pos);
                if (!index.isValid()) return;
                const int sourceRow = proxy_->mapToSource(index).row();

                QMenu menu(this);
                QAction* queue = menu.addAction(tr("Добавить в очередь"));
                QAction* toPlaylist = menu.addAction(tr("Добавить в плейлист…"));
                const QAction* chosen = menu.exec(view_->viewport()->mapToGlobal(pos));
                if (chosen == queue) {
                    emit trackQueued(sourceRow);
                } else if (chosen == toPlaylist) {
                    emit trackPlaylistRequested(sourceRow);
                }
            });

    albumsView_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(albumsView_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                QListWidgetItem* item = albumsView_->itemAt(pos);
                if (item == nullptr) return;
                const QList<int> rows = rowsFromAlbumItem(item);

                QMenu menu(this);
                QAction* queue = menu.addAction(tr("Добавить в очередь"));
                QAction* toPlaylist = menu.addAction(tr("Добавить в плейлист…"));
                const QAction* chosen =
                    menu.exec(albumsView_->viewport()->mapToGlobal(pos));
                if (rows.isEmpty()) return;
                if (chosen == queue) {
                    emit albumQueued(rows);
                } else if (chosen == toPlaylist) {
                    emit albumPlaylistRequested(rows);
                }
            });

    // Восстановление последней папки библиотеки
    QSettings settings;
    const QString saved = settings.value(kFolderKey).toString();
    if (!saved.isEmpty() &&
        std::filesystem::is_directory(std::filesystem::u8path(saved.toStdString()))) {
        hasCustomFolder_ = true;
        folderLabel_->setText(saved);
        library_.scan(std::filesystem::u8path(saved.toStdString()));
    } else if (!library_.tracks().empty()) {
        folderLabel_->setText(tr("Треков в библиотеке: %1")
                                  .arg(static_cast<qint64>(library_.tracks().size())));
    }
    const QString savedMode = settings.value(kViewModeKey, QStringLiteral("tracks")).toString();
    const int modeIndex = savedMode == QStringLiteral("albums") ? 1 : 0;
    viewModeCombo_->setCurrentIndex(modeIndex);
    applyViewMode(modeIndex);
    rebuildAlbums();
}

void LibraryPanel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        search_->setPlaceholderText(tr("Поиск по названию…"));
        viewModeCombo_->setItemText(0, tr("Все треки"));
        viewModeCombo_->setItemText(1, tr("Альбомы"));
        viewModeCombo_->setToolTip(tr("Вид каталога"));
        model_->refreshHeaders();
        rebuildAlbums();
        if (!hasCustomFolder_) {
            if (library_.tracks().empty()) {
                folderLabel_->setText(tr("Папка не выбрана"));
            } else {
                folderLabel_->setText(
                    tr("Треков в библиотеке: %1")
                        .arg(static_cast<qint64>(library_.tracks().size())));
            }
        }
    }
    QWidget::changeEvent(event);
}

void LibraryPanel::applyViewMode(int index) {
    if (viewStack_ == nullptr) return;
    const int mode = index == 1 ? 1 : 0;
    viewStack_->setCurrentIndex(mode);
    QSettings().setValue(kViewModeKey,
                         mode == 1 ? QStringLiteral("albums") : QStringLiteral("tracks"));
}

void LibraryPanel::filterAlbums(const QString& text) {
    if (albumsView_ == nullptr) return;
    const QString needle = text.trimmed();
    for (int i = 0; i < albumsView_->count(); ++i) {
        QListWidgetItem* item = albumsView_->item(i);
        const QString haystack = item->data(Qt::UserRole + 1).toString();
        item->setHidden(!needle.isEmpty() &&
                        !haystack.contains(needle, Qt::CaseInsensitive));
    }
}

void LibraryPanel::rebuildAlbums() {
    if (albumsView_ == nullptr) return;
    const QList<int> selected = rowsFromAlbumItem(albumsView_->currentItem());
    albumsView_->clear();

    std::vector<AlbumGroup> groups;
    const auto& tracks = library_.tracks();
    for (int row = 0; row < static_cast<int>(tracks.size()); ++row) {
        const Track& track = tracks[static_cast<std::size_t>(row)];
        const QString album = track.album.trimmed();
        const QString artist = track.artist.trimmed();
        const QString title = album.isEmpty() ? tr("Без альбома") : album;
        const QString key = album.isEmpty()
                                ? QStringLiteral("\x01") + artist.toCaseFolded()
                                : album.toCaseFolded() + QLatin1Char('\x1f') +
                                      artist.toCaseFolded();
        auto it = std::find_if(groups.begin(), groups.end(),
                               [&key](const AlbumGroup& group) { return group.key == key; });
        if (it == groups.end()) {
            AlbumGroup group;
            group.key = key;
            group.title = title;
            group.artist = artist;
            groups.push_back(std::move(group));
            it = std::prev(groups.end());
        }
        it->rows.append(row);
        if (it->coverData.isEmpty() && !track.coverData.isEmpty()) {
            it->coverData = track.coverData;
        }
    }

    std::sort(groups.begin(), groups.end(), [](const AlbumGroup& a, const AlbumGroup& b) {
        const int titleCmp =
            QString::compare(a.title, b.title, Qt::CaseInsensitive);
        if (titleCmp != 0) return titleCmp < 0;
        const int artistCmp =
            QString::compare(a.artist, b.artist, Qt::CaseInsensitive);
        if (artistCmp != 0) return artistCmp < 0;
        return a.key < b.key;
    });

    for (AlbumGroup& group : groups) {
        std::sort(group.rows.begin(), group.rows.end(), [&tracks](int a, int b) {
            const int aNumber = tracks[static_cast<std::size_t>(a)].trackNumber;
            const int bNumber = tracks[static_cast<std::size_t>(b)].trackNumber;
            const int aRank = aNumber > 0 ? aNumber : std::numeric_limits<int>::max();
            const int bRank = bNumber > 0 ? bNumber : std::numeric_limits<int>::max();
            if (aRank != bRank) return aRank < bRank;
            return QString::compare(tracks[static_cast<std::size_t>(a)].title,
                                    tracks[static_cast<std::size_t>(b)].title,
                                    Qt::CaseInsensitive) < 0;
        });

        const QString artist = group.artist.isEmpty() ? QStringLiteral("—") : group.artist;
        auto* item = new QListWidgetItem(albumsView_);
        item->setText(group.title + QLatin1Char('\n') + artist + QLatin1Char('\n') +
                      tr("Треков: %1").arg(group.rows.size()));
        item->setIcon(QIcon(albumCover(group.coverData)));
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        item->setToolTip(group.title + QStringLiteral(" — ") + artist);
        QVariantList rows;
        QStringList searchParts{group.title, artist};
        for (int row : group.rows) {
            rows.append(row);
            const Track& track = tracks[static_cast<std::size_t>(row)];
            searchParts << track.title;
        }
        item->setData(Qt::UserRole, rows);
        item->setData(Qt::UserRole + 1, searchParts.join(QLatin1Char('\n')));
        if (!selected.isEmpty() && group.rows == selected) {
            albumsView_->setCurrentItem(item);
        }
    }
    filterAlbums(search_ != nullptr ? search_->text() : QString());
}

std::vector<Track> LibraryPanel::tracksFrom(int sourceRow) const {
    const auto& tracks = library_.tracks();
    if (sourceRow < 0 || sourceRow >= static_cast<int>(tracks.size())) return {};

    std::vector<Track> result;
    bool started = false;
    for (int row = 0; row < proxy_->rowCount(); ++row) {
        const int source = proxy_->mapToSource(proxy_->index(row, 0)).row();
        if (source < 0 || source >= static_cast<int>(tracks.size())) continue;
        if (!started) {
            if (source != sourceRow) continue;
            started = true;
        }
        result.push_back(tracks[static_cast<std::size_t>(source)]);
    }
    // Строка скрыта фильтром поиска — очередь не строим.
    return result;
}

void LibraryPanel::chooseFolder() {
    QSettings settings;
    const QString saved = settings.value(kFolderKey).toString();
    const QString start = saved.isEmpty() ? QDir::homePath() : saved;

    // Нативный системный проводник (в Qt — штатный QFileDialog)
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Выберите папку с музыкой"),
                                                          start, QFileDialog::ShowDirsOnly);
    if (dir.isEmpty()) return;

    settings.setValue(kFolderKey, dir);
    hasCustomFolder_ = true;
    folderLabel_->setText(dir);
    library_.scan(std::filesystem::u8path(dir.toStdString()));
}
