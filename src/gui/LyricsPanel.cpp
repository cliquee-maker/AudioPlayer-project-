#include "gui/LyricsPanel.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QBrush>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QPalette>
#include <QStackedWidget>
#include <QTextEdit>
#include <QVBoxLayout>

#include <functional>

namespace {

// QTextEdit со стандартным меню, в которое добавлен пункт «Свернуть».
class LyricsTextEdit : public QTextEdit {
public:
    explicit LyricsTextEdit(QWidget* parent = nullptr) : QTextEdit(parent) {}

    std::function<void()> onCollapse;

protected:
    void contextMenuEvent(QContextMenuEvent* event) override {
        QMenu* menu = createStandardContextMenu();
        menu->addSeparator();
        QAction* collapse = menu->addAction(tr("Свернуть"));
        const QAction* chosen = menu->exec(event->globalPos());
        if (chosen == collapse && onCollapse) onCollapse();
        delete menu;
        event->accept();
    }
};

// QListWidget для LRC-строк с таким же пунктом «Свернуть» в контекстном меню.
class LyricsListWidget : public QListWidget {
public:
    explicit LyricsListWidget(QWidget* parent = nullptr) : QListWidget(parent) {}

    std::function<void()> onCollapse;

protected:
    void contextMenuEvent(QContextMenuEvent* event) override {
        QMenu menu(this);
        QAction* collapse = menu.addAction(tr("Свернуть"));
        if (menu.exec(event->globalPos()) == collapse && onCollapse) {
            onCollapse();
        }
        event->accept();
    }
};

}  // namespace

LyricsPanel::LyricsPanel(QWidget* parent) : QWidget(parent) {
    stack_ = new QStackedWidget(this);

    auto* text = new LyricsTextEdit(stack_);
    text->onCollapse = [this] { emit collapseRequested(); };
    text_ = text;
    text_->setObjectName(QStringLiteral("lyricsTextEdit"));
    text_->setReadOnly(true);
    text_->setAcceptRichText(false);
    text_->setPlaceholderText(tr("Здесь появится текст песни…"));
    text_->setFrameShape(QFrame::StyledPanel);

    auto* syncedList = new LyricsListWidget(stack_);
    syncedList->onCollapse = [this] { emit collapseRequested(); };
    syncedList_ = syncedList;
    syncedList_->setObjectName(QStringLiteral("syncedLyricsList"));
    syncedList_->setWordWrap(true);
    syncedList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    syncedList_->setSelectionMode(QAbstractItemView::NoSelection);
    syncedList_->setFocusPolicy(Qt::ClickFocus);
    syncedList_->setFrameShape(QFrame::StyledPanel);
    syncedList_->viewport()->setCursor(Qt::PointingHandCursor);
    syncedList_->setToolTip(tr("Нажмите на строку для перемотки"));

    connect(syncedList_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item == nullptr) return;
        emit seekRequested(item->data(Qt::UserRole).toLongLong());
    });
    connect(syncedList_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        if (item == nullptr) return;
        emit seekRequested(item->data(Qt::UserRole).toLongLong());
    });

    stack_->addWidget(text_);
    stack_->addWidget(syncedList_);
    stack_->setCurrentWidget(text_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addWidget(stack_, 1);
}

void LyricsPanel::showLoading() {
    state_ = State::Loading;
    lastPositionMs_ = 0;
    updateDisplay();
}

void LyricsPanel::showLyrics(const LyricsResult& result) {
    state_ = State::Result;
    lastResult_ = result;
    updateDisplay();
}

void LyricsPanel::clear() {
    state_ = State::Empty;
    lastResult_ = LyricsResult{};
    lastPositionMs_ = 0;
    updateDisplay();
}

void LyricsPanel::setPositionMs(qint64 positionMs) {
    lastPositionMs_ = positionMs;
    if (syncedLines_.isEmpty()) return;

    const int nextIndex = activeLrcLineIndex(syncedLines_, positionMs);
    if (nextIndex == activeLine_) return;

    applyLineStyle(activeLine_, false);
    activeLine_ = nextIndex;
    applyLineStyle(activeLine_, true);

    if (activeLine_ >= 0 && activeLine_ < syncedList_->count()) {
        syncedList_->scrollToItem(syncedList_->item(activeLine_),
                                  QAbstractItemView::PositionAtCenter);
    }
}

void LyricsPanel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        text_->setPlaceholderText(tr("Здесь появится текст песни…"));
        syncedList_->setToolTip(tr("Нажмите на строку для перемотки"));
        updateDisplay();
    }
    QWidget::changeEvent(event);
}

void LyricsPanel::applyLineStyle(int index, bool active) {
    if (index < 0 || index >= syncedList_->count()) return;
    QListWidgetItem* item = syncedList_->item(index);
    if (item == nullptr) return;

    QFont font = syncedList_->font();
    font.setBold(active);
    item->setFont(font);
    if (active) {
        item->setForeground(QBrush(palette().color(QPalette::Highlight)));
    } else {
        item->setForeground(QBrush());
    }
}

void LyricsPanel::updateDisplay() {
    auto showPlainText = [this](const QString& content) {
        syncedLines_.clear();
        syncedList_->clear();
        activeLine_ = -1;
        stack_->setCurrentWidget(text_);
        text_->setPlainText(content);
    };

    switch (state_) {
    case State::Empty:
        syncedLines_.clear();
        syncedList_->clear();
        activeLine_ = -1;
        stack_->setCurrentWidget(text_);
        text_->clear();
        return;
    case State::Loading:
        showPlainText(tr("Загрузка текста…"));
        return;
    case State::Result:
        break;
    }

    switch (lastResult_.status) {
    case LyricsResult::Status::Ok: {
        const QVector<LrcLine> parsed = parseLrc(lastResult_.synced);
        if (!parsed.isEmpty()) {
            syncedLines_ = parsed;
            syncedList_->clear();
            activeLine_ = -1;
            for (const LrcLine& line : syncedLines_) {
                auto* item = new QListWidgetItem(line.text, syncedList_);
                item->setData(Qt::UserRole, line.timeMs);
            }
            stack_->setCurrentWidget(syncedList_);
            setPositionMs(lastPositionMs_);
            return;
        }
        showPlainText(!lastResult_.plain.isEmpty() ? lastResult_.plain
                                                   : lastResult_.synced);
        return;
    }
    case LyricsResult::Status::Instrumental:
        showPlainText(tr("Инструментальная композиция (без текста)."));
        return;
    case LyricsResult::Status::NotFound:
        showPlainText(tr("Текст песни не найден."));
        return;
    case LyricsResult::Status::Error: {
        QString msg = lastResult_.error.isEmpty()
            ? tr("Не удалось загрузить текст песни.")
            : QCoreApplication::translate("App", lastResult_.error.toUtf8().constData());
        if (msg.isEmpty()) msg = lastResult_.error;
        showPlainText(msg);
        return;
    }
    }
}
