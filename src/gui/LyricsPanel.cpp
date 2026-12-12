#include "gui/LyricsPanel.hpp"

#include "lyrics/LyricsTypes.hpp"

#include <QAction>
#include <QContextMenuEvent>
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
    text_->setPlainText(tr("Загрузка текста…"));
}

void LyricsPanel::showLyrics(const LyricsResult& result) {
    switch (result.status) {
    case LyricsResult::Status::Ok:
        text_->setPlainText(!result.plain.isEmpty() ? result.plain : result.synced);
        return;
    case LyricsResult::Status::Instrumental:
        text_->setPlainText(tr("Инструментальная композиция (без текста)."));
        return;
    case LyricsResult::Status::NotFound:
        text_->setPlainText(tr("Текст песни не найден."));
        return;
    case LyricsResult::Status::Error:
        text_->setPlainText(result.error.isEmpty() ? tr("Не удалось загрузить текст песни.")
                                                  : result.error);
        return;
    }
}

void LyricsPanel::clear() {
    text_->clear();
}
