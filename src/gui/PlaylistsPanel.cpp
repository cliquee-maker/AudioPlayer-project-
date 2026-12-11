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

    auto* header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(createButton);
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

    auto* right = new QVBoxLayout;
    right->setSpacing(6);
    right->addWidget(addTracksButton_, 0, Qt::AlignLeft);
    right->addWidget(playButton_, 0, Qt::AlignLeft);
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
    connect(addTracksButton_, &QPushButton::clicked, this, &PlaylistsPanel::addTracks);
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
                if (menu.exec(tracks_->viewport()->mapToGlobal(pos)) == queue) {
                    emit trackQueueRequested(name, row);
                }
            });
    connect(&store_, &PlaylistStore::changed, this, &PlaylistsPanel::refresh);

    retranslateUi_ = [this, title, backButton, createButton, hint] {
        title->setText(tr("Мои плейлисты"));
        backButton->setText(tr("К каталогу"));
        createButton->setText(tr("Создать плейлист"));
        hint->setText(
            tr("Выберите плейлист и нажмите «Добавить треки…» либо используйте "
               "ПКМ в каталоге."));
        addTracksButton_->setText(tr("Добавить треки…"));
        playButton_->setText(tr("Играть"));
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
}
