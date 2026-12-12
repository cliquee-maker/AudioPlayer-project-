#include "gui/QueuePanel.hpp"

#include "library/Playlist.hpp"
#include "library/Track.hpp"

#include <QAction>
#include <QContextMenuEvent>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QString trackLabel(const Track& track) {
    QString title = track.title;
    if (title.isEmpty()) title = QString::fromStdString(track.path.filename().string());
    return title + QStringLiteral(" — ") + track.artist;
}

}  // namespace

QueuePanel::QueuePanel(Playlist& playlist, QWidget* parent)
    : QWidget(parent), playlist_(playlist) {
    list_ = new QListWidget(this);
    list_->setObjectName(QStringLiteral("queueList"));
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list_, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        showCollapseMenu(list_->mapToGlobal(pos));
    });
    connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        emit playRequested(list_->row(item));
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this] { updateButtons(); });

    emptyLabel_ = new QLabel(tr("Очередь пуста"), this);
    emptyLabel_->setObjectName(QStringLiteral("queueEmptyLabel"));
    emptyLabel_->setAlignment(Qt::AlignCenter);
    emptyLabel_->setStyleSheet(QStringLiteral("color: gray;"));
    emptyLabel_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(emptyLabel_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) { showCollapseMenu(emptyLabel_->mapToGlobal(pos)); });

    upButton_ = new QToolButton(this);
    upButton_->setObjectName(QStringLiteral("queueUpButton"));
    upButton_->setText(QStringLiteral("↑"));
    upButton_->setToolTip(tr("Выше"));
    downButton_ = new QToolButton(this);
    downButton_->setObjectName(QStringLiteral("queueDownButton"));
    downButton_->setText(QStringLiteral("↓"));
    downButton_->setToolTip(tr("Ниже"));
    removeButton_ = new QToolButton(this);
    removeButton_->setObjectName(QStringLiteral("queueRemoveButton"));
    removeButton_->setText(tr("Удалить"));
    removeButton_->setToolTip(tr("Убрать из очереди"));

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(4);
    buttons->addWidget(upButton_);
    buttons->addWidget(downButton_);
    buttons->addStretch(1);
    buttons->addWidget(removeButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addWidget(emptyLabel_, 1);
    layout->addWidget(list_, 1);
    layout->addLayout(buttons);

    connect(upButton_, &QToolButton::clicked, this, [this] {
        const int row = list_->currentRow();
        playlist_.move(row, row - 1);
        list_->setCurrentRow(row - 1);
        updateButtons();
    });
    connect(downButton_, &QToolButton::clicked, this, [this] {
        const int row = list_->currentRow();
        playlist_.move(row, row + 1);
        list_->setCurrentRow(row + 1);
        updateButtons();
    });
    connect(removeButton_, &QToolButton::clicked, this, [this] {
        const int row = list_->currentRow();
        playlist_.removeAt(row);
        const int remaining = playlist_.size() - 1;
        list_->setCurrentRow(qMin(row, remaining));
        updateButtons();
    });

    connect(&playlist_, &Playlist::changed, this, &QueuePanel::refresh);
    // Сдвиг текущего индекса меняет только пометку «▶ » — перерисовываем.
    connect(&playlist_, &Playlist::currentChanged, this, &QueuePanel::refresh);

    refresh();
}

void QueuePanel::contextMenuEvent(QContextMenuEvent* event) {
    showCollapseMenu(event->globalPos());
    event->accept();
}

void QueuePanel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        emptyLabel_->setText(tr("Очередь пуста"));
        upButton_->setToolTip(tr("Выше"));
        downButton_->setToolTip(tr("Ниже"));
        removeButton_->setText(tr("Удалить"));
        removeButton_->setToolTip(tr("Убрать из очереди"));
    }
    QWidget::changeEvent(event);
}

void QueuePanel::refresh() {
    const int selected = list_->currentRow();
    list_->clear();
    for (int i = 0; i < playlist_.size(); ++i) {
        const bool current = i == playlist_.currentIndex();
        const QString label = trackLabel(playlist_.at(i));
        list_->addItem(current ? QStringLiteral("▶ ") + label : label);
    }

    const bool empty = playlist_.size() == 0;
    list_->setVisible(!empty);
    emptyLabel_->setVisible(empty);

    if (!empty) {
        int row = selected;
        if (row < 0 || row >= playlist_.size()) row = playlist_.currentIndex();
        if (row >= 0 && row < playlist_.size()) list_->setCurrentRow(row);
    }
    updateButtons();
}

void QueuePanel::updateButtons() {
    const int size = playlist_.size();
    const int row = list_->currentRow();
    upButton_->setEnabled(row > 0);
    downButton_->setEnabled(row >= 0 && row + 1 < size);
    removeButton_->setEnabled(row >= 0);
}

void QueuePanel::showCollapseMenu(const QPoint& globalPos) {
    QMenu menu(this);
    QAction* collapse = menu.addAction(tr("Свернуть"));
    if (menu.exec(globalPos) == collapse) emit collapseRequested();
}
