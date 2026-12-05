#pragma once

// ============================================================================
// LrclibClient — асинхронный клиент LRCLIB (блок C2).
//
// Основной запрос /api/get, при 404 — /api/search с выбором ближайшего по
// длительности и артисту. 429/503 повторяются с учётом Retry-After (не более
// двух раз). Таймаут и лимит размера ответа заданы константами.
//
// Сеть не обязательна для тестов: HttpHandler можно подменить и отдавать
// заранее заготовленные коды/тела без реальных запросов.
// ============================================================================

#include "lyrics/LyricsTypes.hpp"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

struct HttpReply {
    int status = 0;
    QByteArray body;
    QString error;          // сетевая ошибка (status == 0)
    int retryAfterMs = -1;  // из Retry-After, если сервер прислал
};

class LrclibClient : public QObject {
    Q_OBJECT
public:
    using HttpHandler = std::function<void(
        const QUrl& url, int timeoutMs,
        std::function<void(const HttpReply&)> done)>;

    explicit LrclibClient(QObject* parent = nullptr);
    ~LrclibClient() override;

    // Подмена транспорта для тестов. Пустой handler возвращает сетевой.
    void setHttpHandler(HttpHandler handler);

    void setNetworkEnabled(bool enabled);
    bool networkEnabled() const;

    // Для тестов/прокси: по умолчанию https://lrclib.net
    void setBaseUrl(const QUrl& base);

    // Для тестов: сколько раз повторять 429/503 и пауза, если Retry-After нет.
    void setRetryPolicy(int maxRetries, int fallbackDelayMs);

    void request(const Track& track);
    void cancel();

    // --- Чистые функции: сборка URL и разбор ответов (тестируются без сети) ---
    static QUrl getUrl(const QUrl& base, const Track& track);
    static QUrl searchUrl(const QUrl& base, const Track& track);
    static LyricsResult parseGetBody(int status, const QByteArray& body);
    static LyricsResult parseSearchBody(const QByteArray& body, const Track& track);

signals:
    void finished(const QString& cacheKey, const LyricsResult& result);

private:
    void startGet(const Track& track, const QString& key, int attempt, quint64 generation);
    void startSearch(const Track& track, const QString& key, int attempt, quint64 generation);
    void handleRetry(const QUrl& url, const Track& track, const QString& key,
                     int attempt, quint64 generation, bool search,
                     const HttpReply& reply);
    void performNetworkGet(const QUrl& url, int timeoutMs,
                           const std::function<void(const HttpReply&)>& done);

    HttpHandler handler_;
    QNetworkAccessManager* manager_ = nullptr;
    QNetworkReply* activeReply_ = nullptr;
    QUrl baseUrl_ = QUrl(QStringLiteral("https://lrclib.net"));
    bool enabled_ = true;
    int maxRetries_ = 2;
    int fallbackDelayMs_ = 1000;
    quint64 generation_ = 0;
    QString currentKey_;
};
