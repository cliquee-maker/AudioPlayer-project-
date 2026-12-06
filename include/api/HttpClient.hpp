#pragma once

// ============================================================================
// Общий HTTP-слой (D1).
//
// IHttpClient — минимальный интерфейс, который можно подменить в тестах.
// HttpClient — реализация на QNetworkAccessManager: таймаут, лимит размера,
// отмена, backoff на 429/503 с учётом Retry-After.
//
// Клиенты (MusicBrainz, ListenBrainz) получают не QNetworkReply*, а результат
// HttpResult, поэтому не зависят от Qt Network в тестах.
// ============================================================================

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

struct HttpResult {
    int status = 0;
    QByteArray body;
    QHash<QString, QString> headers;
    QString error;  // сетевая/локальная ошибка; status == 0

    bool ok() const {
        return error.isEmpty() && status >= 200 && status < 300;
    }
};

class IHttpClient {
public:
    virtual ~IHttpClient() = default;

    virtual void get(const QUrl& url,
                     const QHash<QString, QString>& headers,
                     std::function<void(const HttpResult&)> done) = 0;

    // Отменяет текущий запрос; поздний ответ уже не придёт.
    virtual void cancel() = 0;
};

class QNetworkAccessManager;
class QNetworkReply;

class HttpClient : public QObject, public IHttpClient {
    Q_OBJECT
public:
    explicit HttpClient(QObject* parent = nullptr);
    ~HttpClient() override;

    void get(const QUrl& url, const QHash<QString, QString>& headers,
             std::function<void(const HttpResult&)> done) override;
    void cancel() override;

    void setTimeoutMs(int ms);
    int timeoutMs() const;

    // Количество повторов на 429/503 и базовая пауза экспоненциального backoff.
    void setRetryPolicy(int maxRetries, int baseDelayMs);

    // User-Agent + Accept: application/json (токены добавляет вызывающий).
    static QHash<QString, QString> jsonHeaders();

private:
    void startRequest(const QUrl& url, const QHash<QString, QString>& headers,
                      int attempt, quint64 generation,
                      const std::function<void(const HttpResult&)>& done);
    void finishWithError(const std::function<void(const HttpResult&)>& done,
                         const QString& error);

    QNetworkAccessManager* manager_ = nullptr;
    QNetworkReply* activeReply_ = nullptr;
    quint64 generation_ = 0;
    int timeoutMs_ = 15'000;
    int maxRetries_ = 2;  // 1 запрос + 2 повтора = максимум 3 попытки (D1)
    int baseDelayMs_ = 1000;
};
