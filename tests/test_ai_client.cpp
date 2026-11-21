#include "core/assistant.h"
#include "net/ai_client.h"
#include "security/ai_key_store.h"

#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

using namespace dmu::ai;

namespace {

// Мінімальний HTTP-сервер: читає запит, віддає заздалегідь заданий сирий відповідь частинами.
class FakeServer : public QObject
{
public:
    explicit FakeServer(QByteArray response, bool hold = false) : response_(std::move(response)), hold_(hold)
    {
        QVERIFY2(server_.listen(QHostAddress::LocalHost, 0), "listen");
        connect(&server_, &QTcpServer::newConnection, this, [this] {
            socket_ = server_.nextPendingConnection();
            connect(socket_, &QTcpSocket::readyRead, this, [this] {
                request_ += socket_->readAll();
                if (replied_ || !request_.contains("\r\n\r\n")) return;
                replied_ = true;
                // тіло POST може ще дочитуватись — для тестів достатньо заголовків
                for (qsizetype i = 0; i < response_.size(); i += 7) socket_->write(response_.mid(i, 7)), socket_->flush();
                if (!hold_) socket_->disconnectFromHost();
            });
        });
    }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/v1/messages").arg(server_.serverPort())); }
    QByteArray request() const { return request_; }

private:
    QTcpServer server_;
    QTcpSocket *socket_{};
    QByteArray response_;
    QByteArray request_;
    bool hold_;
    bool replied_{false};
};

QByteArray sse(const QByteArray &body)
{
    return "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n" + body;
}

} // namespace

class AiClientTest : public QObject
{
    Q_OBJECT
private slots:
    void streamsTextAndSendsHeaders()
    {
        FakeServer server(sse(
            "event: content_block_delta\r\n"
            "data: {\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"При\"}}\r\n\r\n"
            "data: {\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"віт\"}}\r\n\r\n"
            "data: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"max_tokens\"}}\r\n\r\n"
            "data: {\"type\":\"message_stop\"}"));  // останній рядок без перенесення
        Client client;
        QVERIFY(client.setEndpointForTests(server.url()));
        QSignalSpy texts(&client, &Client::text);
        QSignalSpy done(&client, &Client::finished);
        client.stream(QStringLiteral("sk-ant-test-key-0123456789"), QByteArrayLiteral("{}"));
        QVERIFY(done.wait(5000));
        QString all;
        for (const auto &t : texts) all += t.at(0).toString();
        QCOMPARE(all, QStringLiteral("Привіт"));
        QCOMPARE(done.first().at(0).toBool(), true);
        QCOMPARE(done.first().at(2).toBool(), true);  // обрізано max_tokens
        const QByteArray req = server.request().toLower();
        QVERIFY(req.contains("x-api-key: sk-ant-test-key-0123456789"));
        QVERIFY(req.contains("anthropic-version: 2023-06-01"));
        QVERIFY(req.contains("accept: text/event-stream"));
    }

    void httpErrorIsMapped()
    {
        const QByteArray body = R"({"type":"error","error":{"type":"authentication_error","message":"invalid"}})";
        FakeServer server("HTTP/1.1 401 Unauthorized\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        Client client;
        QVERIFY(client.setEndpointForTests(server.url()));
        QSignalSpy done(&client, &Client::finished);
        client.stream(QStringLiteral("k"), "{}");
        QVERIFY(done.wait(5000));
        QCOMPARE(done.first().at(0).toBool(), false);
        QVERIFY(done.first().at(1).toString().contains(QStringLiteral("недійсний")));
    }

    void redirectIsNotFollowed()
    {
        FakeServer server("HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:1/evil\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        Client client;
        QVERIFY(client.setEndpointForTests(server.url()));
        QSignalSpy done(&client, &Client::finished);
        client.stream(QStringLiteral("k"), "{}");
        QVERIFY(done.wait(5000));
        QCOMPARE(done.first().at(0).toBool(), false);
        QVERIFY(done.first().at(1).toString().contains(QStringLiteral("HTTP 302")));
    }

    void streamErrorEventFails()
    {
        FakeServer server(sse("data: {\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"x\"}}\n\n"));
        Client client;
        QVERIFY(client.setEndpointForTests(server.url()));
        QSignalSpy done(&client, &Client::finished);
        client.stream(QStringLiteral("k"), "{}");
        QVERIFY(done.wait(5000));
        QCOMPARE(done.size(), 1);
        QCOMPARE(done.first().at(0).toBool(), false);
        QVERIFY(done.first().at(1).toString().contains(QStringLiteral("перевантажено")));
    }

    void cancelSilencesSignals()
    {
        FakeServer server(sse("data: {\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"a\"}}\n\n"), true);
        Client client;
        QVERIFY(client.setEndpointForTests(server.url()));
        QSignalSpy done(&client, &Client::finished);
        client.stream(QStringLiteral("k"), "{}");
        QTest::qWait(200);
        client.cancel();
        QVERIFY(!client.isBusy());
        QTest::qWait(300);
        QCOMPARE(done.size(), 0);
    }

    void onlyLoopbackEndpointAccepted()
    {
        Client client;
        QVERIFY(!client.setEndpointForTests(QUrl(QStringLiteral("https://evil.example/v1/messages"))));
        QVERIFY(!client.setEndpointForTests(QUrl(QStringLiteral("http://192.168.0.1/"))));
        QCOMPARE(Client::endpoint().host(), QStringLiteral("api.anthropic.com"));
        QCOMPARE(Client::endpoint().scheme(), QStringLiteral("https"));
    }

    void keyStoreRejectsInvalidKeysAndRoundTripsWhenDpapiExists()
    {
        QTemporaryDir dir;
        KeyStore store(dir.filePath(QStringLiteral("sub/ai_key.bin")));
        QVERIFY(!store.has());
        QVERIFY(!store.save(QStringLiteral("not-a-key")));
        QVERIFY(!store.has());
        const QString good = QStringLiteral("sk-ant-api03-abcdefghijklmnopqrstuvwxyz_0123-XYZ");
        if (!store.save(good)) QSKIP("DPAPI недоступний на цій платформі");
        QVERIFY(store.has());
        QCOMPARE(store.load().value_or(QString()), good);
        QFile raw(dir.filePath(QStringLiteral("sub/ai_key.bin")));
        QVERIFY(raw.open(QIODevice::ReadOnly));
        QVERIFY(!raw.readAll().contains("sk-ant"));  // на диску лише шифротекст
        raw.close();  // Windows не дозволяє видалити відкритий файл
        QVERIFY(store.remove());
        QVERIFY(!store.has());
    }
};

QTEST_MAIN(AiClientTest)
#include "test_ai_client.moc"
