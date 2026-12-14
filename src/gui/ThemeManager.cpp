#include "gui/ThemeManager.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QFile>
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

    if (normalized == QStringLiteral("dark")) {
        app->setStyleSheet(loadResourceText(QStringLiteral(":/themes/dark.qss")));
    } else if (normalized == QStringLiteral("light")) {
        app->setStyleSheet(loadResourceText(QStringLiteral(":/themes/light.qss")));
    } else {
        app->setStyleSheet(QString());
    }
}

QString ThemeManager::currentTheme() {
    return activeThemeStorage();
}
