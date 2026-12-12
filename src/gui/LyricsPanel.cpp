#include "gui/LyricsPanel.hpp"

#include <QAction>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QEvent>
#include <QFrame>
#include <QMenu>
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

}  // namespace

LyricsPanel::LyricsPanel(QWidget* parent) : QWidget(parent) {
    auto* text = new LyricsTextEdit(this);
    text->onCollapse = [this] { emit collapseRequested(); };
    text_ = text;
    text_->setObjectName(QStringLiteral("lyricsTextEdit"));
    text_->setReadOnly(true);
    text_->setAcceptRichText(false);
    text_->setPlaceholderText(tr("Здесь появится текст песни…"));
    text_->setFrameShape(QFrame::StyledPanel);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addWidget(text_, 1);
}

void LyricsPanel::showLoading() {
    state_ = State::Loading;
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
    updateDisplay();
}

void LyricsPanel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        text_->setPlaceholderText(tr("Здесь появится текст песни…"));
        updateDisplay();
    }
    QWidget::changeEvent(event);
}

void LyricsPanel::updateDisplay() {
    switch (state_) {
    case State::Empty:
        text_->clear();
        return;
    case State::Loading:
        text_->setPlainText(tr("Загрузка текста…"));
        return;
    case State::Result:
        break;
    }

    switch (lastResult_.status) {
    case LyricsResult::Status::Ok:
        text_->setPlainText(!lastResult_.plain.isEmpty() ? lastResult_.plain
                                                         : lastResult_.synced);
        return;
    case LyricsResult::Status::Instrumental:
        text_->setPlainText(tr("Инструментальная композиция (без текста)."));
        return;
    case LyricsResult::Status::NotFound:
        text_->setPlainText(tr("Текст песни не найден."));
        return;
    case LyricsResult::Status::Error: {
        QString msg = lastResult_.error.isEmpty()
            ? tr("Не удалось загрузить текст песни.")
            : QCoreApplication::translate("App", lastResult_.error.toUtf8().constData());
        if (msg.isEmpty()) msg = lastResult_.error;
        text_->setPlainText(msg);
        return;
    }
    }
}
