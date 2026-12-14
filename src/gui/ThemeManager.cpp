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

QString loadResourceText(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(file.readAll());
}

QPalette makeLightPalette() {
    QPalette p;
    p.setColor(QPalette::Window, QColor(QStringLiteral("#f8fafc")));
    p.setColor(QPalette::WindowText, QColor(QStringLiteral("#0f172a")));
    p.setColor(QPalette::Base, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#f1f5f9")));
    p.setColor(QPalette::Text, QColor(QStringLiteral("#0f172a")));
    p.setColor(QPalette::Button, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::ButtonText, QColor(QStringLiteral("#0f172a")));
    p.setColor(QPalette::BrightText, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#0f172a")));
    p.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#64748b")));
    p.setColor(QPalette::Highlight, QColor(QStringLiteral("#2563eb")));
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
    p.setColor(QPalette::Window, QColor(QStringLiteral("#18181b")));
    p.setColor(QPalette::WindowText, QColor(QStringLiteral("#f4f4f5")));
    p.setColor(QPalette::Base, QColor(QStringLiteral("#232329")));
    p.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#1e1e24")));
    p.setColor(QPalette::Text, QColor(QStringLiteral("#f4f4f5")));
    p.setColor(QPalette::Button, QColor(QStringLiteral("#27272f")));
    p.setColor(QPalette::ButtonText, QColor(QStringLiteral("#f4f4f5")));
    p.setColor(QPalette::BrightText, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#232329")));
    p.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#f4f4f5")));
    p.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#71717a")));
    p.setColor(QPalette::Highlight, QColor(QStringLiteral("#3b82f6")));
    p.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
    p.setColor(QPalette::Link, QColor(QStringLiteral("#60a5fa")));
    p.setColor(QPalette::Mid, QColor(QStringLiteral("#383842")));
    p.setColor(QPalette::Dark, QColor(QStringLiteral("#18181b")));
    p.setColor(QPalette::Light, QColor(QStringLiteral("#3f3f46")));

    const QColor disabledText(QStringLiteral("#71717a"));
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
    return QStringLiteral("system");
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
    } else {
        app->setPalette(systemPalette);
        app->setStyleSheet(QString());
    }
}

QString ThemeManager::currentTheme() {
    return activeThemeStorage();
}
