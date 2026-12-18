#include "gui/ThemeManager.hpp"

#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QFile>
#include <QPalette>
#include <QtGlobal>

static void ensureThemesResource() {
    Q_INIT_RESOURCE(themes);
}

namespace {

QString& activeThemeStorage() {
    static QString active = QStringLiteral("system");
    return active;
}

QColor& customGradientStartStorage() {
    static QColor start(QStringLiteral("#0b101b"));
    return start;
}

QColor& customGradientEndStorage() {
    static QColor end(QStringLiteral("#0d1522"));
    return end;
}

QString loadResourceText(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(file.readAll());
}

QPalette makeLightPalette() {
    QPalette p;
    p.setColor(QPalette::Window, QColor(QStringLiteral("#edf2f8")));
    p.setColor(QPalette::WindowText, QColor(QStringLiteral("#0f172a")));
    p.setColor(QPalette::Base, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#eef2f7")));
    p.setColor(QPalette::Text, QColor(QStringLiteral("#0f172a")));
    p.setColor(QPalette::Button, QColor(QStringLiteral("#f6f9fc")));
    p.setColor(QPalette::ButtonText, QColor(QStringLiteral("#1e293b")));
    p.setColor(QPalette::BrightText, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#0f172a")));
    p.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#64748b")));
    p.setColor(QPalette::Highlight, QColor(QStringLiteral("#3b82f6")));
    p.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::Link, QColor(QStringLiteral("#2563eb")));
    p.setColor(QPalette::Mid, QColor(QStringLiteral("#cbd5e1")));
    p.setColor(QPalette::Dark, QColor(QStringLiteral("#94a3b8")));
    p.setColor(QPalette::Light, QColor(QStringLiteral("#ffffff")));

    const QColor disabledText(QStringLiteral("#94a3b8"));
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    return p;
}

QPalette makeDarkPalette() {
    QPalette p;
    p.setColor(QPalette::Window, QColor(QStringLiteral("#0e1420")));
    p.setColor(QPalette::WindowText, QColor(QStringLiteral("#f1f5f9")));
    p.setColor(QPalette::Base, QColor(QStringLiteral("#131a28")));
    p.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#151b26")));
    p.setColor(QPalette::Text, QColor(QStringLiteral("#f1f5f9")));
    p.setColor(QPalette::Button, QColor(QStringLiteral("#1c2436")));
    p.setColor(QPalette::ButtonText, QColor(QStringLiteral("#eef2f8")));
    p.setColor(QPalette::BrightText, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#161c2a")));
    p.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#f1f5f9")));
    p.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#8b9bb4")));
    p.setColor(QPalette::Highlight, QColor(QStringLiteral("#7cc4ff")));
    p.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#0b101b")));
    p.setColor(QPalette::Link, QColor(QStringLiteral("#7dd3fc")));
    p.setColor(QPalette::Mid, QColor(QStringLiteral("#2c374e")));
    p.setColor(QPalette::Dark, QColor(QStringLiteral("#0b101b")));
    p.setColor(QPalette::Light, QColor(QStringLiteral("#394662")));

    const QColor disabledText(QStringLiteral("#64748b"));
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    return p;
}

QPalette makeAdaptivePalette() {
    QPalette p;
    p.setColor(QPalette::Window, QColor(QStringLiteral("#101524")));
    p.setColor(QPalette::WindowText, QColor(QStringLiteral("#f8fafc")));
    p.setColor(QPalette::Base, QColor(QStringLiteral("#121826")));
    p.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#121826")));
    p.setColor(QPalette::Text, QColor(QStringLiteral("#f8fafc")));
    p.setColor(QPalette::Button, QColor(QStringLiteral("#1a2234")));
    p.setColor(QPalette::ButtonText, QColor(QStringLiteral("#f8fafc")));
    p.setColor(QPalette::BrightText, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#101420")));
    p.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#f8fafc")));
    p.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#94a3b8")));
    p.setColor(QPalette::Highlight, QColor(QStringLiteral("#93c5fd")));
    p.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#0f172a")));
    p.setColor(QPalette::Link, QColor(QStringLiteral("#93c5fd")));
    p.setColor(QPalette::Mid, QColor(QStringLiteral("#334155")));
    p.setColor(QPalette::Dark, QColor(QStringLiteral("#0b101b")));
    p.setColor(QPalette::Light, QColor(QStringLiteral("#475569")));

    const QColor disabledText(QStringLiteral("#64748b"));
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    return p;
}

}  // namespace

QString ThemeManager::normalize(const QString& themeId) {
    if (themeId.compare(QStringLiteral("dark"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("dark");
    }
    if (themeId.compare(QStringLiteral("light"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("light");
    }
    if (themeId.compare(QStringLiteral("adaptive"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("adaptive");
    }
    if (themeId.compare(QStringLiteral("custom"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("custom");
    }
    return QStringLiteral("system");
}

void ThemeManager::setCustomGradient(const QColor& start, const QColor& end) {
    if (start.isValid()) customGradientStartStorage() = start;
    if (end.isValid()) customGradientEndStorage() = end;
}

QColor ThemeManager::customGradientStart() {
    return customGradientStartStorage();
}

QColor ThemeManager::customGradientEnd() {
    return customGradientEndStorage();
}

QColor ThemeManager::defaultCustomGradientStart() {
    return QColor(QStringLiteral("#0b101b"));
}

QColor ThemeManager::defaultCustomGradientEnd() {
    return QColor(QStringLiteral("#0d1522"));
}

QString ThemeManager::gradientStyleSheet(const QColor& start, const QColor& end) {
    return QStringLiteral(
               "\nQMainWindow, QWidget#miniPlayerWindow, QDialog {\n"
               "    background: qlineargradient(\n"
               "        x1:0, y1:0, x2:1, y2:1,\n"
               "        stop:0 %1,\n"
               "        stop:1 %2\n"
               "    );\n"
               "}\n")
        .arg(start.name(QColor::HexRgb), end.name(QColor::HexRgb));
}

void ThemeManager::apply(const QString& themeId) {
    ensureThemesResource();
    const QString normalized = normalize(themeId);
    activeThemeStorage() = normalized;

    auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (app == nullptr) return;

    static bool capturedSystemPalette = false;
    static QPalette systemPalette;
    if (!capturedSystemPalette) {
        systemPalette = app->palette();
        capturedSystemPalette = true;
    }

    if (normalized == QStringLiteral("dark")) {
        app->setPalette(makeDarkPalette());
        app->setStyleSheet(loadResourceText(QStringLiteral(":/themes/dark.qss")));
    } else if (normalized == QStringLiteral("light")) {
        app->setPalette(makeLightPalette());
        app->setStyleSheet(loadResourceText(QStringLiteral(":/themes/light.qss")));
    } else if (normalized == QStringLiteral("adaptive")) {
        app->setPalette(makeAdaptivePalette());
        app->setStyleSheet(loadResourceText(QStringLiteral(":/themes/adaptive.qss")));
    } else if (normalized == QStringLiteral("custom")) {
        const QColor start = customGradientStart();
        const QColor end = customGradientEnd();
        const bool lightBase = (start.lightness() + end.lightness()) / 2 > 140;
        app->setPalette(lightBase ? makeLightPalette() : makeDarkPalette());
        QString css = loadResourceText(lightBase ? QStringLiteral(":/themes/light.qss")
                                                 : QStringLiteral(":/themes/dark.qss"));
        css += gradientStyleSheet(start, end);
        app->setStyleSheet(css);
    } else {
        app->setPalette(systemPalette);
        app->setStyleSheet(QString());
    }
}

QString ThemeManager::currentTheme() {
    return activeThemeStorage();
}
