#include "api/ApiCache.hpp"
#include "api/HttpClient.hpp"
#include "api/RateLimiter.hpp"
#include "stats/StatsDatabase.hpp"

#include <QElapsedTimer>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

namespace {

QByteArray httpResponse(int status, const QByteArray& body,
                        const QByteArray& extraHeaders = QByteArray()) {
    QByteArray reason;
    switch (status) {
    case 200: reason = "OK"; break;
    case 429: reason = "Too Many Requests"; break;
    case 503: reason = "Service Unavailable"; break;
    default: reason = "Error"; break;
    }

    QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + " " +
                          reason + "\r\n";
    response += "Content-Type: application/json\r\n";
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    response += "Connection: close\r\n";
    response += extraHeaders;
    response += "\r\n";
    response += body;
    return response;
}

// Мини-сервер для проверки HttpClient без выхода в интернет.
class ScriptedHttpServer : public QTcpServer {
public:
    QList<QByteArray> responses;
    int requests = 0;

protected:
    void incomingConnection(qintptr descriptor) override {
        auto* socket = new QTcpSocket(this);
        if (!socket->setSocketDescriptor(descriptor)) {
            socket->deleteLater();
            return;
        }
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
            if (socket->property("responded").toBool()) return;
            socket->setProperty("responded", true);
            socket->readAll();

            const int index = requests++;
            const QByteArray response =
                index < responses.size()
                    ? responses.at(index)
                    : httpResponse(500, QByteArrayLiteral(R"({"error":"no script"})"));
            socket->write(response);
            socket->disconnectFromHost();
        });
        connect(socket, &QTcpSocket::disconnected,
                socket, &QTcpSocket::deleteLater);
    }
};

}  // namespace

class TestHttp : public QObject {
    Q_OBJECT

private slots:
    void jsonHeadersContainUserAgent();
    void keyForUrlIgnoresOrderAndFragment();
    void apiCachePutGetAndProviderIsolation();
    void apiCacheExpiresPrunesAndClears();
    void rateLimiterSpacesTasks();
    void rateLimiterClearDropsPending();
    void httpClientGetsLocalResponse();
    void httpClientRetries429Locally();
};

void TestHttp::jsonHeadersContainUserAgent() {
    const QHash<QString, QString> headers = HttpClient::jsonHeaders();
    QVERIFY(headers.value(QStringLiteral("User-Agent"))
                .contains(QStringLiteral("LocalAudioPlayer")));
    QCOMPARE(headers.value(QStringLiteral("Accept")),
             QStringLiteral("application/json"));
}

void TestHttp::keyForUrlIgnoresOrderAndFragment() {
    const QUrl first(
        QStringLiteral("https://musicbrainz.org/ws/2/artist/"
                       "?query=Portishead&fmt=json&limit=5"));
    const QUrl second(
        QStringLiteral("https://musicbrainz.org/ws/2/artist/"
                       "?limit=5&fmt=json&query=Portishead#fragment"));

    const QString key = ApiCache::keyForUrl(first);
    QCOMPARE(key, ApiCache::keyForUrl(second));
    QVERIFY(!key.contains(QStringLiteral("musicbrainz.org")));
    QVERIFY(!key.contains(QStringLiteral("https")));
    QVERIFY(key.contains(QStringLiteral("query=Portishead")));
}

void TestHttp::apiCachePutGetAndProviderIsolation() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ApiCache cache(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(cache.isReady(), qPrintable(cache.lastError()));

    const QString key = ApiCache::keyForUrl(
        QUrl(QStringLiteral("https://musicbrainz.org/ws/2/artist/?query=A")));
    QVERIFY(!cache.get(QStringLiteral("musicbrainz"), key).has_value());

    const QByteArray payload = QByteArrayLiteral(R"({"id":"mbid"})");
    QVERIFY(cache.put(QStringLiteral("musicbrainz"), key, payload,
                      ApiCache::kMusicBrainzTtlDays));

    const std::optional<QByteArray> found =
        cache.get(QStringLiteral("musicbrainz"), key);
    QVERIFY(found.has_value());
    QCOMPARE(*found, payload);

    // Ключ URL общий, но провайдеры не должны видеть чужие записи.
    QVERIFY(!cache.get(QStringLiteral("listenbrainz"), key).has_value());
}

void TestHttp::apiCacheExpiresPrunesAndClears() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ApiCache cache(pathFromDb(dir.filePath(QStringLiteral("stats.db"))));
    QVERIFY2(cache.isReady(), qPrintable(cache.lastError()));

    const QString key = QStringLiteral("/api/test?x=1");
    QVERIFY(cache.put(QStringLiteral("listenbrainz"), key,
                      QByteArrayLiteral("{}"), 0));
    QVERIFY(!cache.get(QStringLiteral("listenbrainz"), key).has_value());
    QCOMPARE(cache.pruneExpired(), 1);

    QVERIFY(cache.put(QStringLiteral("musicbrainz"), QStringLiteral("/a"), "{}", 30));
    QVERIFY(cache.put(QStringLiteral("listenbrainz"), QStringLiteral("/b"), "{}", 30));

    QVERIFY(cache.clear(QStringLiteral("musicbrainz")));
    QVERIFY(!cache.get(QStringLiteral("musicbrainz"), QStringLiteral("/a")).has_value());
    QVERIFY(cache.get(QStringLiteral("listenbrainz"), QStringLiteral("/b")).has_value());

    QVERIFY(cache.clear());
    QVERIFY(!cache.get(QStringLiteral("listenbrainz"), QStringLiteral("/b")).has_value());
}

void TestHttp::rateLimiterSpacesTasks() {
    RateLimiter limiter(40);
    QElapsedTimer clock;
    clock.start();

    QList<qint64> starts;
    int done = 0;
    for (int i = 0; i < 3; ++i) {
        limiter.submit([&starts, &done, &clock]() {
            starts.append(clock.elapsed());
            ++done;
        });
    }

    QTRY_COMPARE_WITH_TIMEOUT(done, 3, 3000);
    QCOMPARE(starts.size(), 3);
    QVERIFY(starts.at(1) - starts.at(0) >= 30);
    QVERIFY(starts.at(2) - starts.at(1) >= 30);
}

void TestHttp::rateLimiterClearDropsPending() {
    RateLimiter limiter(1000);
    int ran = 0;
    limiter.submit([&ran]() { ++ran; });
    limiter.submit([&ran]() { ++ran; });
    QCOMPARE(limiter.pending(), 2);

    limiter.clear();
    QCOMPARE(limiter.pending(), 0);
    QTest::qWait(30);
    QCOMPARE(ran, 0);
}

void TestHttp::httpClientGetsLocalResponse() {
    ScriptedHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.responses = {httpResponse(200, QByteArrayLiteral(R"({"ok":true})"))};

    HttpClient client;
    bool done = false;
    HttpResult result;
    client.get(
        QUrl(QStringLiteral("http://127.0.0.1:%1/api/test?b=2&a=1")
                 .arg(server.serverPort())),
        HttpClient::jsonHeaders(),
        [&done, &result](const HttpResult& value) {
            result = value;
            done = true;
        });

    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
    QCOMPARE(result.status, 200);
    QCOMPARE(result.body, QByteArrayLiteral(R"({"ok":true})"));
    QVERIFY(result.ok());
}

void TestHttp::httpClientRetries429Locally() {
    ScriptedHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.responses = {
        httpResponse(429, QByteArrayLiteral("{}"), QByteArrayLiteral("Retry-After: 0\r\n")),
        httpResponse(200, QByteArrayLiteral(R"({"retried":true})")),
    };

    HttpClient client;
    client.setRetryPolicy(2, 1);

    bool done = false;
    HttpResult result;
    client.get(
        QUrl(QStringLiteral("http://127.0.0.1:%1/api/retry").arg(server.serverPort())),
        HttpClient::jsonHeaders(),
        [&done, &result](const HttpResult& value) {
            result = value;
            done = true;
        });

    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
    QCOMPARE(server.requests, 2);
    QCOMPARE(result.status, 200);
    QCOMPARE(result.body, QByteArrayLiteral(R"({"retried":true})"));
}

QTEST_GUILESS_MAIN(TestHttp)
#include "test_http.moc"
