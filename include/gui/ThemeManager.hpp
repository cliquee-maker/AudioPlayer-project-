#pragma once

#include <QString>

class ThemeManager {
public:
    static QString normalize(const QString& themeId);
    static void apply(const QString& themeId);
    static QString currentTheme();
};
