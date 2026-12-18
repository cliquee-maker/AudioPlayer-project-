#pragma once

#include <QColor>
#include <QString>

class ThemeManager {
public:
    static QString normalize(const QString& themeId);
    static void apply(const QString& themeId);
    static QString currentTheme();

    // Пользовательский градиент фона для темы "custom".
    static void setCustomGradient(const QColor& start, const QColor& end);
    static QColor customGradientStart();
    static QColor customGradientEnd();
    static QColor defaultCustomGradientStart();
    static QColor defaultCustomGradientEnd();
    static QString gradientStyleSheet(const QColor& start, const QColor& end);
};
