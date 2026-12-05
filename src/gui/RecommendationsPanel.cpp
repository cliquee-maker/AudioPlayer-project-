#include "gui/RecommendationsPanel.hpp"

#include "library/Playlist.hpp"
#include "library/PlaylistStore.hpp"

#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QPushButton>
#include <QSize>
#include <QStyle>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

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
    auto* title = new QLabel(tr("Рекомендации"), this);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    titleFont.setPointSize(titleFont.pointSize() + 3);
    title->setFont(titleFont);

    auto* backButton = new QPushButton(tr("К каталогу"), this);
    backButton->setIcon(style()->standardIcon(QStyle::SP_ArrowBack));
    connect(backButton, &QPushButton::clicked, this, &RecommendationsPanel::backRequested);

    auto* header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(backButton);

    auto* subtitle = new QLabel(
        tr("Папки собраны по вашим локальным файлам"), this);
    subtitle->setStyleSheet(QStringLiteral("color: gray;"));

    statusLabel_ = new QLabel(tr("Алгоритм рекомендаций ещё не подключён."), this);
    statusLabel_->setStyleSheet(QStringLiteral("color: gray;"));
    statusLabel_->setWordWrap(true);

    cards_ = new QHBoxLayout;
    cards_->setSpacing(8);

    auto* apiCaption = new QLabel(tr("Рекомендации из API"), this);
    apiCaption->setObjectName(QStringLiteral("recommendationsCaption"));

    apiText_ = new QTextEdit(this);
    apiText_->setReadOnly(true);
    apiText_->setAcceptRichText(false);
    apiText_->setFrameShape(QFrame::StyledPanel);
    apiText_->setPlainText(
        tr("Здесь появятся текстовые рекомендации, полученные из API.\n\n"
           "Пока это заглушка. Пример будущего ответа:\n\n"
           "• «Вечерний джаз» — подборка на основе ваших локальных треков.\n"
           "• «Похоже на …» — исполнители, которые уже есть в библиотеке.\n"
           "• «Открытия недели» — новые имена в ваших любимых жанрах.\n\n"
           "(Текст заполняется модулем рекомендаций.)"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(8);
    layout->addLayout(header);
    layout->addWidget(subtitle);
    layout->addLayout(cards_);
    layout->addWidget(statusLabel_);
    layout->addWidget(apiCaption);
    layout->addWidget(apiText_, 1);

    connect(&store_, &PlaylistStore::changed, this, &RecommendationsPanel::refresh);
    // ensureRecommended() вызывается до создания окна — начальные четыре
    // записи сигнала уже не пришлют, поэтому строим карточки сразу.
    refresh();
}

void RecommendationsPanel::refresh() {
    while (QLayoutItem* item = cards_->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    for (const PlaylistStore::Entry& entry : store_.playlists()) {
        if (entry.kind != PlaylistStore::Kind::Recommendation) continue;
        auto* card = makeFolderCard(
            entry.name, tr("Треков: %1").arg(entry.playlist->size()), this);
        card->setObjectName(QStringLiteral("recommendationCard"));
        card->setToolTip(
            tr("Плейлист рекомендаций; наполнение выполняется отдельным алгоритмом"));
        connect(card, &QToolButton::clicked, this, [this, name = entry.name] {
            const PlaylistStore::Entry* found = store_.find(name);
            const int count = found != nullptr ? found->playlist->size() : 0;
            statusLabel_->setText(
                tr("Плейлист «%1»: треков %2. Наполнение выполнит отдельный "
                   "алгоритм рекомендаций.")
                    .arg(name)
                    .arg(count));
        });
        cards_->addWidget(card, 1);
    }
}
