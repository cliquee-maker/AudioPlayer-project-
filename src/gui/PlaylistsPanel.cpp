#include "gui/PlaylistsPanel.hpp"

#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"
#include "library/Track.hpp"

#include <QAction>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QStyle>
#include <QVBoxLayout>

namespace {

QString trackLabel(const Track& track) {
    QString title = track.title;
    if (title.isEmpty()) title = QString::fromStdString(track.path.filename().string());
    return title + QStringLiteral(" — ") + track.artist;
}

}  // namespace

PlaylistsPanel::PlaylistsPanel(PlaylistStore& store, QWidget* parent)
    : QWidget(parent), store_(store) {
    auto* title = new QLabel(tr("Мои плейлисты"), this);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    titleFont.setPointSize(titleFont.pointSize() + 3);
    title->setFont(titleFont);

    auto* backButton = new QPushButton(tr("К каталогу"), this);
    backButton->setIcon(style()->standardIcon(QStyle::SP_ArrowBack));
    connect(backButton, &QPushButton::clicked, this, &PlaylistsPanel::backRequested);

    auto* createButton = new QPushButton(tr("Создать плейлист"), this);
    connect(createButton, &QPushButton::clicked, this, &PlaylistsPanel::createPlaylist);

    deletePlaylistButton_ = new QPushButton(tr("Удалить плейлист"), this);
    deletePlaylistButton_->setObjectName(QStringLiteral("deletePlaylistButton"));
    deletePlaylistButton_->setEnabled(false);
    connect(deletePlaylistButton_, &QPushButton::clicked, this,
            &PlaylistsPanel::deletePlaylist);

    auto* header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(createButton);
    header->addWidget(deletePlaylistButton_);
    header->addWidget(backButton);

    auto* hint = new QLabel(
        tr("Выберите плейлист и нажмите «Добавить треки…» либо используйте "
           "ПКМ в каталоге."),
        this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: gray;"));

    playlists_ = new QListWidget(this);
    playlists_->setObjectName(QStringLiteral("playlistsList"));

    tracks_ = new QListWidget(this);
    tracks_->setObjectName(QStringLiteral("playlistTracksList"));

    addTracksButton_ = new QPushButton(tr("Добавить треки…"), this);
    addTracksButton_->setObjectName(QStringLiteral("addTracksButton"));
    addTracksButton_->setEnabled(false);

    playButton_ = new QPushButton(tr("Играть"), this);
    playButton_->setObjectName(QStringLiteral("playPlaylistButton"));
    playButton_->setEnabled(false);

    deleteTrackButton_ = new QPushButton(tr("Удалить трек"), this);
    deleteTrackButton_->setObjectName(QStringLiteral("deleteTrackButton"));
    deleteTrackButton_->setEnabled(false);

    auto* trackButtons = new QHBoxLayout;
    trackButtons->setSpacing(6);
    trackButtons->addWidget(addTracksButton_);
    trackButtons->addWidget(deleteTrackButton_);
    trackButtons->addWidget(playButton_);
    trackButtons->addStretch(1);

    auto* right = new QVBoxLayout;
    right->setSpacing(6);
    right->addLayout(trackButtons);
    right->addWidget(tracks_, 1);

    auto* lists = new QHBoxLayout;
    lists->setSpacing(8);
    lists->addWidget(playlists_, 1);
    lists->addLayout(right, 2);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(8);
    layout->addLayout(header);
    layout->addWidget(hint);
    layout->addLayout(lists, 1);

    connect(playlists_, &QListWidget::currentRowChanged, this,
            [this] { refreshTracks(); });
    connect(tracks_, &QListWidget::currentRowChanged, this,
            [this] { updateButtons(); });
    connect(addTracksButton_, &QPushButton::clicked, this, &PlaylistsPanel::addTracks);
    connect(deleteTrackButton_, &QPushButton::clicked, this,
            &PlaylistsPanel::deleteTrack);
    connect(playButton_, &QPushButton::clicked, this, [this] {
        const QString name = selectedName();
        if (!name.isEmpty()) emit playRequested(name);
    });

    // ПКМ по треку плейлиста добавляет его в активную очередь без автозапуска.
    // QAbstractItemView пересылает QContextMenuEvent самому view: политика
    // и сигнал — на списке, pos остаётся в координатах viewport.
    tracks_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tracks_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                QListWidgetItem* item = tracks_->itemAt(pos);
                if (item == nullptr) return;
                const int row = tracks_->row(item);
                const QString name = selectedName();
                if (name.isEmpty()) return;

                QMenu menu(this);
                QAction* queue = menu.addAction(tr("Добавить в очередь"));
                menu.addSeparator();
                QAction* remove = menu.addAction(tr("Удалить трек"));
                QAction* chosen = menu.exec(tracks_->viewport()->mapToGlobal(pos));
                if (chosen == queue) {
                    emit trackQueueRequested(name, row);
                } else if (chosen == remove) {
                    store_.removeTrack(name, row);
                }
            });
    connect(&store_, &PlaylistStore::changed, this, &PlaylistsPanel::refresh);

    retranslateUi_ = [this, title, backButton, createButton, hint] {
        title->setText(tr("Мои плейлисты"));
        backButton->setText(tr("К каталогу"));
        createButton->setText(tr("Создать плейлист"));
        deletePlaylistButton_->setText(tr("Удалить плейлист"));
        hint->setText(
            tr("Выберите плейлист и нажмите «Добавить треки…» либо используйте "
               "ПКМ в каталоге."));
        addTracksButton_->setText(tr("Добавить треки…"));
        playButton_->setText(tr("Играть"));
        deleteTrackButton_->setText(tr("Удалить трек"));
    };

    refresh();
}

void PlaylistsPanel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange && retranslateUi_) {
        retranslateUi_();
        refresh();
    }
    QWidget::changeEvent(event);
}

void PlaylistsPanel::createPlaylist() {
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Новый плейлист"), tr("Название:"),
                                               QLineEdit::Normal, QString(), &ok);
    if (!ok) return;
    if (!store_.create(name)) {
        QMessageBox::warning(this, tr("Новый плейлист"),
                             tr("Введите уникальное непустое название."));
        return;
    }
    const QString created = name.trimmed();
    for (int i = 0; i < playlists_->count(); ++i) {
        if (playlists_->item(i)->data(Qt::UserRole).toString().compare(
                created, Qt::CaseInsensitive) == 0) {
            playlists_->setCurrentRow(i);
            break;
        }
    }
}

void PlaylistsPanel::deletePlaylist() {
    const QString name = selectedName();
    if (!name.isEmpty()) store_.removePlaylist(name);
}

void PlaylistsPanel::addTracks() {
    if (selectedName().isEmpty()) return;
    QSettings settings;
    const QString start =
        settings.value(QStringLiteral("library/folder"), QDir::homePath()).toString();
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Добавить треки"), start,
        tr("Аудиофайлы (*.mp3 *.wav *.ogg *.flac);;Все файлы (*)"));
    addFiles(files);
}

void PlaylistsPanel::addFiles(const QStringList& files) {
    const QString name = selectedName();
    if (name.isEmpty()) return;
    for (const QString& file : files) {
        const QFileInfo info(file);
        if (!info.isFile() || !info.isReadable()) continue;
        Track track;
        track.path = std::filesystem::u8path(info.absoluteFilePath().toStdString());
        track.title = info.completeBaseName();
        // Дубликаты разрешены: фильтр и уникальность — задача вызывающего.
        store_.addTrack(name, track);
    }
}

void PlaylistsPanel::deleteTrack() {
    const QString name = selectedName();
    const int row = tracks_->currentRow();
    if (name.isEmpty() || row < 0) return;
    store_.removeTrack(name, row);
}

QString PlaylistsPanel::selectedName() const {
    const QListWidgetItem* item = playlists_->currentItem();
    return item != nullptr ? item->data(Qt::UserRole).toString() : QString();
}

void PlaylistsPanel::refresh() {
    const QString selected = selectedName();
    const QSignalBlocker blocker(playlists_);  // перестройка не меняет выбор сама
    playlists_->clear();
    for (const PlaylistStore::Entry& entry : store_.playlists()) {
        if (entry.kind != PlaylistStore::Kind::User) continue;
        auto* item = new QListWidgetItem(
            entry.name + QLatin1Char('\n') + tr("Треков: %1").arg(entry.playlist->size()),
            playlists_);
        item->setData(Qt::UserRole, entry.name);
        if (entry.name.compare(selected, Qt::CaseInsensitive) == 0) {
            playlists_->setCurrentItem(item);
        }
    }
    if (playlists_->currentItem() == nullptr && playlists_->count() > 0) {
        playlists_->setCurrentRow(0);
    }
    refreshTracks();
}

void PlaylistsPanel::refreshTracks() {
    tracks_->clear();
    const QString name = selectedName();
    const PlaylistStore::Entry* entry = name.isEmpty() ? nullptr : store_.find(name);
    int count = 0;
    if (entry != nullptr) {
        for (int i = 0; i < entry->playlist->size(); ++i) {
            tracks_->addItem(trackLabel(entry->playlist->at(i)));
        }
        count = entry->playlist->size();
    }
    addTracksButton_->setEnabled(entry != nullptr);
    playButton_->setEnabled(count > 0);
    updateButtons();
}

void PlaylistsPanel::updateButtons() {
    const bool hasPlaylist = !selectedName().isEmpty();
    const bool hasTrack = hasPlaylist && tracks_->currentRow() >= 0;
    deletePlaylistButton_->setEnabled(hasPlaylist);
    deleteTrackButton_->setEnabled(hasTrack);
}
