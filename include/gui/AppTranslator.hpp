#pragma once

#include <QString>
#include <QTranslator>

// Встроенный QTranslator для переключения интерфейса между русским (исходные
// строки tr()) и английским на лету без .qm и LinguistTools.
class AppTranslator : public QTranslator {
    Q_OBJECT
public:
    explicit AppTranslator(QObject* parent = nullptr);

    bool isEmpty() const override;
    QString translate(const char* context, const char* sourceText,
                      const char* disambiguation = nullptr,
                      int n = -1) const override;

    static void apply(const QString& language);
    static QString currentLanguage();
};
