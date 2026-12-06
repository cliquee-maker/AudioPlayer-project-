#include "api/HttpClient.hpp"

#include "api/ApiConfig.hpp"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QSslSocket>
#include <QTimer>
#include <QVariant>

#include <algorithm>

namespace {

constexpr qint64 kMaxResponseBytes = 2 * 1024 * 1024;
constexpr int kMaxRetryDelayMs = 30'000;

int retryAfterMs(const QNetworkReply* reply) {
    bool ok = false;
    const int seconds = reply->rawHeader("Retry-After").toInt(&ok);
    if (!ok || seconds < 0) return -1;
    return std::min(seconds * 1000, kMaxRetryDelayMs);
}

int backoffDelayMs(int attempt, int baseDelayMs) {
    const int exponent = std::min(attempt, 10);
    // qint64, чтобы baseDelayMs * 2^attempt не переполнял int.
    const qint64 base = std::min<qint64>(
        static_cast<qint64>(baseDelayMs) * (1LL << exponent),
        kMaxRetryDelayMs);
    // Jitter до 30%, чтобы несколько клиентов не били сервер синхронно.
    const int jitter = QRandomGenerator::global()->bounded(
        static_cast<int>(base * 3 / 10) + 1);
    return static_cast<int>(base) + jitter;
}

}  // namespace

HttpClient::HttpClient(QObject* parent)
    : QObject(parent), manager_(new QNetworkAccessManager(this)) {}

HttpClient::~HttpClient() = default;

QHash<QString, QString> HttpClient::jsonHeaders() {
    return {
        {QStringLiteral("User-Agent"), QString::fromUtf8(kUserAgent)},
        {QStringLiteral("Accept"), QStringLiteral("application/json")},
    };
}

void HttpClient::setTimeoutMs(int ms) {
    timeoutMs_ = std::max(0, ms);
}

int HttpClient::timeoutMs() const {
    return timeoutMs_;
}

void HttpClient::setRetryPolicy(int maxRetries, int baseDelayMs) {
    maxRetries_ = std::max(0, maxRetries);
    baseDelayMs_ = std::clamp(baseDelayMs, 0, kMaxRetryDelayMs);
}

void HttpClient::get(const QUrl& url, const QHash<QString, QString>& headers,
                     std::function<void(const HttpResult&)> done) {
    ++generation_;
    if (activeReply_ != nullptr) {
        activeReply_->abort();
        activeReply_ = nullptr;
    }
    startRequest(url, headers, 0, generation_, done);
}

void HttpClient::cancel() {
    ++generation_;
    if (activeReply_ != nullptr) {
        activeReply_->abort();
        activeReply_ = nullptr;
    }
}

void HttpClient::finishWithError(
    const std::function<void(const HttpResult&)>& done, const QString& error) {
    HttpResult result;
    result.error = error;
    done(result);
}

void HttpClient::startRequest(
    const QUrl& url, const QHash<QString, QString>& headers, int attempt,
    quint64 generation, const std::function<void(const HttpResult&)>& done) {
    // Не игнорируем SSL: без рабочего бэкенда HTTPS запросы бессмысленны.
    if (url.scheme() == QStringLiteral("https") && !QSslSocket::supportsSsl()) {
        finishWithError(done,
                        QStringLiteral("HTTPS недоступен: установите OpenSSL"));
        return;
    }

    QNetworkRequest request(url);
    if (!headers.contains(QStringLiteral("User-Agent"))) {
        request.setHeader(QNetworkRequest::UserAgentHeader,
                          QString::fromUtf8(kUserAgent));
    }
    if (!headers.contains(QStringLiteral("Accept"))) {
        request.setRawHeader("Accept", "application/json");
    }
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        request.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    }
    request.setTransferTimeout(timeoutMs_);

    QNetworkReply* reply = manager_->get(request);
    activeReply_ = reply;

    connect(reply, &QNetworkReply::downloadProgress, this,
            [reply](qint64 received, qint64) {
                if (received > kMaxResponseBytes) {
                    reply->setProperty("apiResponseTooLarge", true);
                    reply->abort();
                }
            });

    connect(reply, &QNetworkReply::finished, this,
            [this, reply, url, headers, attempt, generation, done]() {
                // Заголовки читаем до deleteLater; сам ответ может быть уже не нужен.
                const int headerDelay = retryAfterMs(reply);

                if (activeReply_ == reply) activeReply_ = nullptr;
                reply->deleteLater();

                // Ответ устаревшего запроса: гасим его, но reply всё равно чистим.
                if (generation != generation_) return;

                HttpResult result;
                result.status = reply->attribute(
                                    QNetworkRequest::HttpStatusCodeAttribute)
                                    .toInt();
                result.body = reply->readAll();
                const auto pairs = reply->rawHeaderPairs();
                for (const auto& pair : pairs) {
                    result.headers.insert(QString::fromUtf8(pair.first),
                                          QString::fromUtf8(pair.second));
                }

                if (reply->error() != QNetworkReply::NoError &&
                    result.status == 0) {
                    result.error = reply->errorString();
                }
                if (reply->property("apiResponseTooLarge").toBool() ||
                    result.body.size() > kMaxResponseBytes) {
                    result.error = QStringLiteral("Ответ API слишком большой");
                    result.body.clear();
                }

                if ((result.status == 429 || result.status == 503) &&
                    attempt < maxRetries_ && result.error.isEmpty()) {
                    const int delay = headerDelay >= 0
                        ? headerDelay
                        : backoffDelayMs(attempt, baseDelayMs_);
                    QTimer::singleShot(
                        delay, this, [this, url, headers, attempt, generation,
                                      done]() {
                            if (generation == generation_) {
                                startRequest(url, headers, attempt + 1,
                                             generation, done);
                            }
                        });
                    return;
                }

                done(result);
            });
}
