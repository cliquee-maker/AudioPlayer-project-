#include "gui/RecommendationsPanel.hpp"

#include "gui/LibraryModel.hpp"
#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"
#include "library/Track.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QCoreApplication>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLayoutItem>
#include <QMenu>
#include <QPushButton>
#include <QSize>
#include <QStackedWidget>
#include <QStyle>
#include <QTableView>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>

#include <utility>
#include <vector>

namespace {

QString displayFolderName(const QString& name) {
    const QString translated = QCoreApplication::translate(
        "RecommendationsPanel", name.toUtf8().constData());
    return translated.isEmpty() ? name : translated;
}

QToolButton* makeFolderCard(const QString& title, const QString& hint, QWidget* parent) {
    auto* card = new QToolButton(parent);
    card->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    card->setIcon(card->style()->standardIcon(QStyle::SP_DirIcon));
    card->setIconSize(QSize(48, 48));
    card->setText(title + QLatin1Char('\n') + hint);
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    card->setMinimumHeight(104);
    card->setCursor(Qt::PointingHandCursor);
    return card;
}

}  // namespace

RecommendationsPanel::RecommendationsPanel(PlaylistStore& store, QWidget* parent)
    : QWidget(parent), store_(store) {
    pages_ = new QStackedWidget(this);

    // --- Страница 1: карточки рекомендательных папок и текст из API ---
    overviewPage_ = new QWidget(pages_);
    auto* title = new QLabel(tr("Рекомендации"), overviewPage_);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    titleFont.setPointSize(titleFont.pointSize() + 3);
    title->setFont(titleFont);

    auto* backButton = new QPushButton(tr("К каталогу"), overviewPage_);
    backButton->setIcon(style()->standardIcon(QStyle::SP_ArrowBack));
    connect(backButton, &QPushButton::clicked, this, &RecommendationsPanel::backRequested);

    auto* header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(backButton);

    auto* subtitle = new QLabel(
        tr("Папки собраны по вашим локальным файлам"), overviewPage_);
    subtitle->setStyleSheet(QStringLiteral("color: gray;"));

    cards_ = new QHBoxLayout;
    cards_->setSpacing(8);

    auto* apiCaption = new QLabel(tr("Рекомендации из API"), overviewPage_);
    apiCaption->setObjectName(QStringLiteral("recommendationsCaption"));

    auto* refreshApiButton = new QPushButton(tr("Обновить"), overviewPage_);
    refreshApiButton->setObjectName(QStringLiteral("refreshApiButton"));
    connect(refreshApiButton, &QPushButton::clicked, this,
            &RecommendationsPanel::apiRefreshRequested);

    auto* apiHeader = new QHBoxLayout;
    apiHeader->setSpacing(8);
    apiHeader->addWidget(apiCaption);
    apiHeader->addStretch(1);
    apiHeader->addWidget(refreshApiButton);

    apiText_ = new QTextEdit(overviewPage_);
    apiText_->setObjectName(QStringLiteral("recommendationsApiText"));
    apiText_->setReadOnly(true);
    apiText_->setAcceptRichText(false);
    apiText_->setFrameShape(QFrame::StyledPanel);
    apiText_->setPlainText(
        tr("Нажмите «Обновить» или откройте раздел, чтобы загрузить "
           "рекомендации из MusicBrainz и ListenBrainz."));

    auto* overviewLayout = new QVBoxLayout(overviewPage_);
    overviewLayout->setContentsMargins(6, 6, 6, 6);
    overviewLayout->setSpacing(8);
    overviewLayout->addLayout(header);
    overviewLayout->addWidget(subtitle);
    overviewLayout->addLayout(cards_);
    overviewLayout->addLayout(apiHeader);
    overviewLayout->addWidget(apiText_, 1);

    // --- Страница 2: содержимое выбранной папки как в каталоге ---
    folderPage_ = new QWidget(pages_);
    folderTitle_ = new QLabel(folderPage_);
    folderTitle_->setObjectName(QStringLiteral("recommendationFolderTitle"));
    QFont folderFont = folderTitle_->font();
    folderFont.setBold(true);
    folderFont.setPointSize(folderFont.pointSize() + 3);
    folderTitle_->setFont(folderFont);

    playButton_ = new QPushButton(tr("Играть"), folderPage_);
    playButton_->setObjectName(QStringLiteral("playRecommendationButton"));
    playButton_->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    playButton_->setEnabled(false);
    connect(playButton_, &QPushButton::clicked, this, [this] {
        if (!openedName_.isEmpty()) emit playRequested(openedName_);
    });

    auto* backToFoldersButton = new QPushButton(tr("К папкам"), folderPage_);
    backToFoldersButton->setObjectName(QStringLiteral("recommendationBackToFoldersButton"));
    backToFoldersButton->setIcon(style()->standardIcon(QStyle::SP_ArrowBack));
    connect(backToFoldersButton, &QPushButton::clicked, this,
            &RecommendationsPanel::showOverview);

    auto* folderHeader = new QHBoxLayout;
    folderHeader->setSpacing(8);
    folderHeader->addWidget(folderTitle_);
    folderHeader->addStretch(1);
    folderHeader->addWidget(playButton_);
    folderHeader->addWidget(backToFoldersButton);

    folderCount_ = new QLabel(folderPage_);
    folderCount_->setObjectName(QStringLiteral("recommendationFolderCount"));
    folderCount_->setStyleSheet(QStringLiteral("color: gray;"));

    model_ = new LibraryModel(this);
    view_ = new QTableView(folderPage_);
    view_->setObjectName(QStringLiteral("recommendationTracksView"));
    view_->setModel(model_);
    view_->setSelectionBehavior(QAbstractItemView::SelectRows);
    view_->setSelectionMode(QAbstractItemView::SingleSelection);
    view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view_->setAlternatingRowColors(true);
    view_->verticalHeader()->setVisible(false);
    view_->verticalHeader()->setDefaultSectionSize(26);
    view_->setIconSize(QSize(20, 20));
    view_->hideColumn(0);

    auto* tableHeader = view_->horizontalHeader();
    tableHeader->setStretchLastSection(false);
    tableHeader->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tableHeader->setSectionResizeMode(1, QHeaderView::Stretch);
    tableHeader->setSectionResizeMode(2, QHeaderView::Interactive);
    tableHeader->setSectionResizeMode(3, QHeaderView::Interactive);
    tableHeader->setSectionResizeMode(4, QHeaderView::Interactive);
    tableHeader->resizeSection(2, 110);
    tableHeader->resizeSection(3, 100);
    tableHeader->resizeSection(4, 64);

    connect(view_, &QAbstractItemView::activated, this, [this](const QModelIndex& index) {
        if (!openedName_.isEmpty() && index.isValid()) {
            emit trackPlayRequested(openedName_, index.row());
        }
    });
    view_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view_, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex index = view_->indexAt(pos);
        if (!index.isValid() || openedName_.isEmpty()) return;

        QMenu menu(this);
        QAction* queue = menu.addAction(tr("Добавить в очередь"));
        if (menu.exec(view_->viewport()->mapToGlobal(pos)) == queue) {
            emit trackQueueRequested(openedName_, index.row());
        }
    });

    emptyLabel_ = new QLabel(tr("В этой папке пока нет треков"), folderPage_);
    emptyLabel_->setObjectName(QStringLiteral("recommendationEmptyLabel"));
    emptyLabel_->setAlignment(Qt::AlignCenter);
    emptyLabel_->setStyleSheet(QStringLiteral("color: gray;"));

    auto* folderLayout = new QVBoxLayout(folderPage_);
    folderLayout->setContentsMargins(6, 6, 6, 6);
    folderLayout->setSpacing(6);
    folderLayout->addLayout(folderHeader);
    folderLayout->addWidget(folderCount_);
    folderLayout->addWidget(emptyLabel_, 1);
    folderLayout->addWidget(view_, 1);

    pages_->addWidget(overviewPage_);
    pages_->addWidget(folderPage_);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->addWidget(pages_);

    connect(&store_, &PlaylistStore::changed, this, &RecommendationsPanel::refresh);

    retranslateUi_ = [this, title, backButton, subtitle, apiCaption, refreshApiButton,
                      backToFoldersButton] {
        title->setText(tr("Рекомендации"));
        backButton->setText(tr("К каталогу"));
        subtitle->setText(tr("Папки собраны по вашим локальным файлам"));
        apiCaption->setText(tr("Рекомендации из API"));
        refreshApiButton->setText(tr("Обновить"));
        if (!hasCustomApiText_) {
            apiText_->setPlainText(
                tr("Нажмите «Обновить» или откройте раздел, чтобы загрузить "
                   "рекомендации из MusicBrainz и ListenBrainz."));
        }
        playButton_->setText(tr("Играть"));
        backToFoldersButton->setText(tr("К папкам"));
        emptyLabel_->setText(tr("В этой папке пока нет треков"));
    };

    // ensureRecommended() вызывается до создания окна — начальные четыре
    // записи сигнала уже не пришлют, поэтому строим карточки сразу.
    refresh();
}

void RecommendationsPanel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange && retranslateUi_) {
        retranslateUi_();
        model_->refreshHeaders();
        refresh();
    }
    QWidget::changeEvent(event);
}

void RecommendationsPanel::setApiText(const QString& text) {
    hasCustomApiText_ = true;
    apiText_->setPlainText(text);
}

void RecommendationsPanel::refresh() {
    while (QLayoutItem* item = cards_->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    for (const PlaylistStore::Entry& entry : store_.playlists()) {
        if (entry.kind != PlaylistStore::Kind::Recommendation) continue;
        const QString shownName = displayFolderName(entry.name);
        auto* card = makeFolderCard(
            shownName, tr("Треков: %1").arg(entry.playlist->size()), overviewPage_);
        card->setObjectName(QStringLiteral("recommendationCard"));
        card->setProperty("folderName", entry.name);
        card->setToolTip(tr("Открыть подборку «%1»").arg(shownName));
        connect(card, &QToolButton::clicked, this, [this, name = entry.name] {
            openFolder(name);
        });
        cards_->addWidget(card, 1);
    }

    if (!openedName_.isEmpty()) {
        const PlaylistStore::Entry* entry = store_.find(openedName_);
        if (entry != nullptr && entry->kind == PlaylistStore::Kind::Recommendation) {
            refreshTracks();
        } else {
            showOverview();
        }
    }
}

void RecommendationsPanel::openFolder(const QString& name) {
    openedName_ = name;
    refreshTracks();
    pages_->setCurrentWidget(folderPage_);
}

void RecommendationsPanel::showOverview() {
    openedName_.clear();
    pages_->setCurrentWidget(overviewPage_);
}

void RecommendationsPanel::refreshTracks() {
    const PlaylistStore::Entry* entry =
        openedName_.isEmpty() ? nullptr : store_.find(openedName_);
    if (entry != nullptr && entry->kind != PlaylistStore::Kind::Recommendation) {
        entry = nullptr;
    }

    std::vector<Track> tracks;
    if (entry != nullptr) {
        tracks.reserve(static_cast<std::size_t>(entry->playlist->size()));
        for (int i = 0; i < entry->playlist->size(); ++i) {
            tracks.push_back(entry->playlist->at(i));
        }
        folderTitle_->setText(displayFolderName(entry->name));
        folderCount_->setText(tr("Треков: %1").arg(entry->playlist->size()));
    } else {
        folderTitle_->clear();
        folderCount_->clear();
    }

    const bool empty = tracks.empty();
    model_->setTracks(std::move(tracks));
    view_->setVisible(!empty);
    emptyLabel_->setVisible(empty);
    playButton_->setEnabled(!empty);
}
