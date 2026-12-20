#include "gui/LibraryPanel.hpp"

#include "gui/LibraryModel.hpp"
#include "library/MusicLibrary.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QStringList>
#include <QStyle>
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
constexpr int kAlbumHeaderCoverSize = 64;
constexpr int kAlbumKeyRole = Qt::UserRole + 2;

// Ширина секции шапки таблицы: текст заголовка + padding из QSS
// (8 px с каждой стороны) + место под стрелку сортировки и небольшой запас.
int headerSectionWidth(const QTableView* view, int column, int minimum) {
    const QHeaderView* header = view->horizontalHeader();
    const QString title = view->model() != nullptr
        ? view->model()->headerData(column, Qt::Horizontal, Qt::DisplayRole).toString()
        : QString();
    const QFontMetrics metrics(header->font());
    const int needed = metrics.horizontalAdvance(title) + 16 + 18 + 4;
    return std::max(minimum, needed);
}

QPixmap makeAlbumPlaceholder(int size = kAlbumCoverSize) {
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient gradient(0, 0, size, size);
    gradient.setColorAt(0.0, QColor(45, 75, 135));
    gradient.setColorAt(1.0, QColor(35, 35, 75));
    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    const int radius = std::max(6, size / 12);
    painter.drawRoundedRect(0, 0, size, size, radius, radius);
    const QPointF center(size / 2.0, size / 2.0);
    painter.setBrush(QColor(18, 22, 34));
    painter.drawEllipse(center, size * 0.33, size * 0.33);
    painter.setBrush(QColor(79, 140, 255));
    painter.drawEllipse(center, size * 0.11, size * 0.11);
    painter.setBrush(QColor(157, 93, 255));
    painter.drawEllipse(center, size * 0.035, size * 0.035);
    return pixmap;
}

QPixmap albumCover(const QByteArray& coverData, int size = kAlbumCoverSize) {
    QPixmap cover;
    if (coverData.isEmpty() || !cover.loadFromData(coverData)) {
        return makeAlbumPlaceholder(size);
    }
    cover = cover.scaled(size, size, Qt::KeepAspectRatioByExpanding,
                         Qt::SmoothTransformation);
    const int x = (cover.width() - size) / 2;
    const int y = (cover.height() - size) / 2;
    return cover.copy(x, y, size, size);
}

QList<int> rowsFromAlbumItem(const QListWidgetItem* item) {
    QList<int> rows;
    if (item == nullptr) return rows;
    for (const QVariant& value : item->data(Qt::UserRole).toList()) {
        rows.append(value.toInt());
    }
    return rows;
}

bool containsCaseInsensitive(const QStringList& list, const QString& value) {
    for (const QString& item : list) {
        if (item.compare(value, Qt::CaseInsensitive) == 0) return true;
    }
    return false;
}

bool matchesBaseArtist(const QString& trackArtist, const QString& base) {
    if (trackArtist.compare(base, Qt::CaseInsensitive) == 0) return true;
    if (trackArtist.size() <= base.size() ||
        !trackArtist.startsWith(base, Qt::CaseInsensitive)) {
        return false;
    }
    const QString tail = trackArtist.mid(base.size()).toLower();
    static const QStringList kSeparators = {
        QStringLiteral(","),        QStringLiteral(";"),
        QStringLiteral(" feat"),    QStringLiteral(" ft."),
        QStringLiteral(" ft "),     QStringLiteral(" featuring"),
        QStringLiteral(" &"),       QStringLiteral(" x "),
        QStringLiteral(" /"),       QStringLiteral(" ("),
    };
    for (const QString& sep : kSeparators) {
        if (tail.startsWith(sep)) return true;
    }
    return false;
}

QString primaryArtistToken(const QString& artist) {
    const QString lower = artist.toLower();
    static const QStringList kSeparators = {
        QStringLiteral(","),          QStringLiteral(";"),
        QStringLiteral(" feat."),     QStringLiteral(" feat "),
        QStringLiteral(" ft."),       QStringLiteral(" ft "),
        QStringLiteral(" featuring "), QStringLiteral(" / "),
    };
    int earliest = artist.size();
    for (const QString& sep : kSeparators) {
        const int idx = lower.indexOf(sep);
        if (idx > 0 && idx < earliest) earliest = idx;
    }
    return artist.left(earliest).trimmed();
}

QString bestArtistMatch(const QStringList& candidates,
                        const QStringList& nonEmptyArtists) {
    QString best;
    int bestCount = 0;
    for (const QString& candidate : candidates) {
        int count = 0;
        for (const QString& artist : nonEmptyArtists) {
            if (matchesBaseArtist(artist, candidate)) ++count;
        }
        if (count > bestCount ||
            (count == bestCount && count > 0 &&
             (candidate.size() < best.size() ||
              (candidate.size() == best.size() &&
               QString::compare(candidate, best, Qt::CaseInsensitive) < 0)))) {
            bestCount = count;
            best = candidate;
        }
    }
    return bestCount * 2 > nonEmptyArtists.size() ? best : QString();
}

QString resolveAlbumArtist(const QStringList& rawArtists, bool isUnknownAlbum,
                           const QString& variousLabel) {
    QStringList nonEmpty;
    QStringList unique;
    for (const QString& raw : rawArtists) {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty()) continue;
        nonEmpty.append(trimmed);
        if (!containsCaseInsensitive(unique, trimmed)) unique.append(trimmed);
    }
    if (nonEmpty.isEmpty()) return QStringLiteral("—");
    if (unique.size() == 1) return unique.front();

    const QString directMatch = bestArtistMatch(unique, nonEmpty);
    if (!directMatch.isEmpty()) return directMatch;

    if (!isUnknownAlbum) {
        QStringList primaries;
        for (const QString& artist : unique) {
            const QString primary = primaryArtistToken(artist);
            if (!primary.isEmpty() && !containsCaseInsensitive(primaries, primary)) {
                primaries.append(primary);
            }
        }
        const QString primaryMatch = bestArtistMatch(primaries, nonEmpty);
        if (!primaryMatch.isEmpty()) return primaryMatch;
    }
    return variousLabel;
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

    statsButton_ = new QPushButton(tr("Статистика"), this);
    statsButton_->setObjectName(QStringLiteral("libraryStatsButton"));
    statsButton_->setToolTip(tr("Статистика прослушиваний"));

    auto* top = new QHBoxLayout;
    top->setSpacing(6);
    top->addWidget(search_, 1);
    top->addWidget(viewModeCombo_);
    top->addWidget(statsButton_);
    updateTopControlWidths();

    connect(statsButton_, &QPushButton::clicked, this,
            &LibraryPanel::statisticsRequested);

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
    updateColumnWidths();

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

    albumPage_ = new QWidget(this);
    albumPage_->setObjectName(QStringLiteral("libraryAlbumPage"));

    albumCoverLabel_ = new QLabel(albumPage_);
    albumCoverLabel_->setObjectName(QStringLiteral("libraryAlbumCover"));
    albumCoverLabel_->setFixedSize(kAlbumHeaderCoverSize, kAlbumHeaderCoverSize);
    albumCoverLabel_->setPixmap(makeAlbumPlaceholder(kAlbumHeaderCoverSize));

    albumTitleLabel_ = new QLabel(albumPage_);
    albumTitleLabel_->setObjectName(QStringLiteral("libraryAlbumTitle"));
    QFont albumFont = albumTitleLabel_->font();
    albumFont.setBold(true);
    albumFont.setPointSize(albumFont.pointSize() + 3);
    albumTitleLabel_->setFont(albumFont);

    albumMetaLabel_ = new QLabel(albumPage_);
    albumMetaLabel_->setObjectName(QStringLiteral("libraryAlbumMeta"));
    albumMetaLabel_->setStyleSheet(QStringLiteral("color: gray;"));

    auto* albumInfoLayout = new QVBoxLayout;
    albumInfoLayout->setSpacing(2);
    albumInfoLayout->addWidget(albumTitleLabel_);
    albumInfoLayout->addWidget(albumMetaLabel_);

    albumPlayButton_ = new QPushButton(tr("Играть"), albumPage_);
    albumPlayButton_->setObjectName(QStringLiteral("playAlbumButton"));
    albumPlayButton_->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    albumPlayButton_->setEnabled(false);

    albumBackButton_ = new QPushButton(tr("К альбомам"), albumPage_);
    albumBackButton_->setObjectName(QStringLiteral("albumBackToAlbumsButton"));
    albumBackButton_->setIcon(style()->standardIcon(QStyle::SP_ArrowBack));

    auto* albumHeaderLayout = new QHBoxLayout;
    albumHeaderLayout->setSpacing(8);
    albumHeaderLayout->addWidget(albumCoverLabel_);
    albumHeaderLayout->addLayout(albumInfoLayout, 1);
    albumHeaderLayout->addWidget(albumPlayButton_);
    albumHeaderLayout->addWidget(albumBackButton_);

    albumTracksModel_ = new LibraryModel(this);
    albumTracksView_ = new QTableView(albumPage_);
    albumTracksView_->setObjectName(QStringLiteral("libraryAlbumTracksView"));
    albumTracksView_->setModel(albumTracksModel_);
    albumTracksView_->setSelectionBehavior(QAbstractItemView::SelectRows);
    albumTracksView_->setSelectionMode(QAbstractItemView::SingleSelection);
    albumTracksView_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    albumTracksView_->setAlternatingRowColors(true);
    albumTracksView_->verticalHeader()->setVisible(false);
    albumTracksView_->verticalHeader()->setDefaultSectionSize(26);
    albumTracksView_->setIconSize(QSize(20, 20));
    albumTracksView_->hideColumn(0);

    auto* albumTableHeader = albumTracksView_->horizontalHeader();
    albumTableHeader->setStretchLastSection(false);
    albumTableHeader->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    albumTableHeader->setSectionResizeMode(1, QHeaderView::Stretch);
    albumTableHeader->setSectionResizeMode(2, QHeaderView::Interactive);
    albumTableHeader->setSectionResizeMode(3, QHeaderView::Interactive);
    albumTableHeader->setSectionResizeMode(4, QHeaderView::Interactive);
    updateColumnWidths();

    auto* albumPageLayout = new QVBoxLayout(albumPage_);
    albumPageLayout->setContentsMargins(0, 0, 0, 0);
    albumPageLayout->setSpacing(6);
    albumPageLayout->addLayout(albumHeaderLayout);
    albumPageLayout->addWidget(albumTracksView_, 1);

    viewStack_ = new QStackedWidget(this);
    viewStack_->setObjectName(QStringLiteral("libraryViewStack"));
    viewStack_->addWidget(view_);
    viewStack_->addWidget(albumsView_);
    viewStack_->addWidget(albumPage_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);
    layout->addLayout(top);
    layout->addWidget(folderLabel_);
    layout->addWidget(viewStack_, 1);

    connect(search_, &QLineEdit::textChanged, this, [this](const QString& text) {
        proxy_->setFilterFixedString(text);
        filterAlbums(text);
        if (viewStack_->currentWidget() == albumPage_) closeAlbum();
    });
    connect(viewModeCombo_, &QComboBox::currentIndexChanged, this,
            &LibraryPanel::applyViewMode);
    connect(view_, &QAbstractItemView::activated, this, [this](const QModelIndex& index) {
        emit trackActivated(proxy_->mapToSource(index).row());
    });
    connect(albumsView_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item != nullptr) openAlbum(item->data(kAlbumKeyRole).toString());
    });
    connect(albumsView_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        if (item != nullptr) openAlbum(item->data(kAlbumKeyRole).toString());
    });
    connect(albumPlayButton_, &QPushButton::clicked, this, [this] {
        if (!openedAlbumRows_.isEmpty()) emit albumActivated(openedAlbumRows_);
    });
    connect(albumBackButton_, &QPushButton::clicked, this, &LibraryPanel::closeAlbum);
    connect(albumTracksView_, &QAbstractItemView::activated, this,
            [this](const QModelIndex& index) {
                const int row = index.row();
                if (row >= 0 && row < openedAlbumRows_.size()) {
                    emit albumActivated(openedAlbumRows_.mid(row));
                }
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
                QAction* play = menu.addAction(tr("Играть"));
                QAction* queue = menu.addAction(tr("Добавить в очередь"));
                QAction* toPlaylist = menu.addAction(tr("Добавить в плейлист…"));
                const QAction* chosen =
                    menu.exec(albumsView_->viewport()->mapToGlobal(pos));
                if (rows.isEmpty()) return;
                if (chosen == play) {
                    emit albumActivated(rows);
                } else if (chosen == queue) {
                    emit albumQueued(rows);
                } else if (chosen == toPlaylist) {
                    emit albumPlaylistRequested(rows);
                }
            });

    albumTracksView_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(albumTracksView_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                const QModelIndex index = albumTracksView_->indexAt(pos);
                if (!index.isValid()) return;
                const int row = index.row();
                if (row < 0 || row >= openedAlbumRows_.size()) return;
                const int sourceRow = openedAlbumRows_.at(row);

                QMenu menu(this);
                QAction* queue = menu.addAction(tr("Добавить в очередь"));
                QAction* toPlaylist = menu.addAction(tr("Добавить в плейлист…"));
                const QAction* chosen =
                    menu.exec(albumTracksView_->viewport()->mapToGlobal(pos));
                if (chosen == queue) {
                    emit trackQueued(sourceRow);
                } else if (chosen == toPlaylist) {
                    emit trackPlaylistRequested(sourceRow);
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

void LibraryPanel::updateTopControlWidths() {
    if (viewModeCombo_ == nullptr || statsButton_ == nullptr) return;
    viewModeCombo_->setMinimumWidth(0);
    statsButton_->setMinimumWidth(0);
    const int width =
        std::max(viewModeCombo_->sizeHint().width(), statsButton_->sizeHint().width());
    // Выравниваем и высоту: у QComboBox и QPushButton в разных стилях/на разных
    // платформах sizeHint по высоте может отличаться на пару пикселей.
    const int height =
        std::max(viewModeCombo_->sizeHint().height(), statsButton_->sizeHint().height());
    viewModeCombo_->setFixedSize(width, height);
    statsButton_->setFixedSize(width, height);
}

void LibraryPanel::updateColumnWidths() {
    for (QTableView* table : {view_, albumTracksView_}) {
        if (table == nullptr) continue;
        QHeaderView* header = table->horizontalHeader();
        header->resizeSection(2, headerSectionWidth(table, 2, 120));
        header->resizeSection(3, headerSectionWidth(table, 3, 100));
        header->resizeSection(4, headerSectionWidth(table, 4, 120));
    }
}

void LibraryPanel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        search_->setPlaceholderText(tr("Поиск по названию…"));
        viewModeCombo_->setItemText(0, tr("Все треки"));
        viewModeCombo_->setItemText(1, tr("Альбомы"));
        viewModeCombo_->setToolTip(tr("Вид каталога"));
        statsButton_->setText(tr("Статистика"));
        statsButton_->setToolTip(tr("Статистика прослушиваний"));
        updateTopControlWidths();
        albumPlayButton_->setText(tr("Играть"));
        albumBackButton_->setText(tr("К альбомам"));
        model_->refreshHeaders();
        albumTracksModel_->refreshHeaders();
        updateColumnWidths();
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
    openedAlbumKey_.clear();
    openedAlbumRows_.clear();
    viewStack_->setCurrentIndex(mode);
    QSettings().setValue(kViewModeKey,
                         mode == 1 ? QStringLiteral("albums") : QStringLiteral("tracks"));
}

void LibraryPanel::openAlbum(const QString& key) {
    if (key.isEmpty() || viewStack_ == nullptr) return;
    if (openedAlbumKey_ == key && viewStack_->currentWidget() == albumPage_) return;

    const auto it = std::find_if(albums_.begin(), albums_.end(),
                                 [&key](const AlbumEntry& entry) { return entry.key == key; });
    if (it == albums_.end()) return;

    openedAlbumKey_ = key;
    refreshOpenedAlbum();
    viewStack_->setCurrentWidget(albumPage_);
}

void LibraryPanel::closeAlbum() {
    openedAlbumKey_.clear();
    openedAlbumRows_.clear();
    if (viewStack_ != nullptr && viewStack_->currentWidget() == albumPage_) {
        viewStack_->setCurrentWidget(albumsView_);
    }
}

void LibraryPanel::refreshOpenedAlbum() {
    const auto it = std::find_if(albums_.begin(), albums_.end(),
                                 [this](const AlbumEntry& entry) {
                                     return entry.key == openedAlbumKey_;
                                 });
    if (it == albums_.end()) {
        closeAlbum();
        return;
    }

    openedAlbumRows_ = it->rows;
    albumCoverLabel_->setPixmap(albumCover(it->coverData, kAlbumHeaderCoverSize));
    albumTitleLabel_->setText(it->title);
    albumMetaLabel_->setText(it->artist + QStringLiteral(" • ") +
                             tr("Треков: %1").arg(it->rows.size()));
    albumPlayButton_->setEnabled(!it->rows.isEmpty());

    const auto& libraryTracks = library_.tracks();
    std::vector<Track> tracks;
    tracks.reserve(static_cast<std::size_t>(it->rows.size()));
    for (int row : it->rows) {
        if (row >= 0 && row < static_cast<int>(libraryTracks.size())) {
            tracks.push_back(libraryTracks[static_cast<std::size_t>(row)]);
        }
    }
    albumTracksModel_->setTracks(std::move(tracks));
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
    QString selectedKey;
    if (const QListWidgetItem* current = albumsView_->currentItem()) {
        selectedKey = current->data(kAlbumKeyRole).toString();
    }
    albumsView_->clear();

    struct AlbumBuildGroup {
        AlbumEntry entry;
        QStringList rawArtists;
    };

    std::vector<AlbumBuildGroup> groups;
    const auto& tracks = library_.tracks();
    for (int row = 0; row < static_cast<int>(tracks.size()); ++row) {
        const Track& track = tracks[static_cast<std::size_t>(row)];
        const QString album = track.album.trimmed();
        const bool isUnknown = album.isEmpty();
        const QString title = isUnknown ? tr("Без альбома") : album;
        const QString key = isUnknown ? QStringLiteral("\x01") : album.toCaseFolded();

        auto it = std::find_if(groups.begin(), groups.end(),
                               [&key](const AlbumBuildGroup& group) {
                                   return group.entry.key == key;
                               });
        if (it == groups.end()) {
            AlbumBuildGroup group;
            group.entry.key = key;
            group.entry.title = title;
            group.entry.isUnknown = isUnknown;
            groups.push_back(std::move(group));
            it = std::prev(groups.end());
        }
        it->entry.rows.append(row);
        it->rawArtists.append(track.artist);
        if (it->entry.coverData.isEmpty() && !track.coverData.isEmpty()) {
            it->entry.coverData = track.coverData;
        }
    }

    const QString variousLabel = tr("Разные исполнители");
    std::vector<AlbumEntry> entries;
    entries.reserve(groups.size());
    for (AlbumBuildGroup& group : groups) {
        std::sort(group.entry.rows.begin(), group.entry.rows.end(), [&tracks](int a, int b) {
            const int aNumber = tracks[static_cast<std::size_t>(a)].trackNumber;
            const int bNumber = tracks[static_cast<std::size_t>(b)].trackNumber;
            const int aRank = aNumber > 0 ? aNumber : std::numeric_limits<int>::max();
            const int bRank = bNumber > 0 ? bNumber : std::numeric_limits<int>::max();
            if (aRank != bRank) return aRank < bRank;
            const int titleCmp = QString::compare(
                tracks[static_cast<std::size_t>(a)].title,
                tracks[static_cast<std::size_t>(b)].title, Qt::CaseInsensitive);
            if (titleCmp != 0) return titleCmp < 0;
            return a < b;
        });
        group.entry.artist =
            resolveAlbumArtist(group.rawArtists, group.entry.isUnknown, variousLabel);
        entries.push_back(std::move(group.entry));
    }

    std::sort(entries.begin(), entries.end(), [](const AlbumEntry& a, const AlbumEntry& b) {
        if (a.isUnknown != b.isUnknown) return !a.isUnknown;
        const int titleCmp = QString::compare(a.title, b.title, Qt::CaseInsensitive);
        if (titleCmp != 0) return titleCmp < 0;
        return a.key < b.key;
    });

    for (const AlbumEntry& entry : entries) {
        auto* item = new QListWidgetItem(albumsView_);
        item->setText(entry.title + QLatin1Char('\n') + entry.artist + QLatin1Char('\n') +
                      tr("Треков: %1").arg(entry.rows.size()));
        item->setIcon(QIcon(albumCover(entry.coverData)));
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        item->setToolTip(entry.title + QStringLiteral(" — ") + entry.artist);

        QVariantList rows;
        QStringList searchParts{entry.title, entry.artist};
        for (int row : entry.rows) {
            rows.append(row);
            const Track& track = tracks[static_cast<std::size_t>(row)];
            searchParts << track.title;
            const QString trackArtist = track.artist.trimmed();
            if (!trackArtist.isEmpty()) searchParts << trackArtist;
        }
        item->setData(Qt::UserRole, rows);
        item->setData(Qt::UserRole + 1, searchParts.join(QLatin1Char('\n')));
        item->setData(kAlbumKeyRole, entry.key);
        if (!selectedKey.isEmpty() && entry.key == selectedKey) {
            albumsView_->setCurrentItem(item);
        }
    }

    albums_ = std::move(entries);
    filterAlbums(search_ != nullptr ? search_->text() : QString());
    if (!openedAlbumKey_.isEmpty()) refreshOpenedAlbum();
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
