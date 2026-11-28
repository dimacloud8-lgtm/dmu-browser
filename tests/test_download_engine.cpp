#include "net/download_engine.h"

#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QTcpServer>
#include "net/list_updater.h"
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

using namespace dmu;

namespace {

QByteArray makeBody(qint64 size, int seed)
{
    QByteArray b(static_cast<qsizetype>(size), 0);
    for (qint64 i = 0; i < size; ++i)
        b[static_cast<qsizetype>(i)] = static_cast<char>((i * 31 + seed) % 251);
    return b;
}

// Мінімальний HTTP/1.1-сервер: Range, If-Range, ETag, Content-Disposition, помилки.
class TestServer : public QTcpServer
{
public:
    QByteArray body;
    QByteArray etag{"\"v1\""};
    QByteArray disposition;
    bool ranges{true};
    int status{200};
    int requests{0};
    int rangeRequests{0};

    explicit TestServer(QObject *parent = nullptr) : QTcpServer(parent)
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, s, [this, s] { handle(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }

    QUrl url(const QString &path) const { return QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(serverPort()).arg(path)); }

private:
    void handle(QTcpSocket *s)
    {
        buffer_[s].append(s->readAll());
        if (!buffer_[s].contains("\r\n\r\n"))
            return;
        const QList<QByteArray> lines = buffer_.take(s).split('\n');
        QHash<QByteArray, QByteArray> h;
        for (qsizetype i = 1; i < lines.size(); ++i) {
            const qsizetype c = lines[i].indexOf(':');
            if (c > 0)
                h.insert(lines[i].left(c).toLower(), lines[i].mid(c + 1).trimmed());
        }
        ++requests;
        QByteArray out;
        if (status != 200) {
            out = "HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            s->write(out);
            s->disconnectFromHost();
            return;
        }
        const qint64 total = body.size();
        qint64 from = 0, to = total - 1;
        bool partial = false;
        const QByteArray range = h.value("range");
        if (ranges && range.startsWith("bytes=") && (!h.contains("if-range") || h.value("if-range") == etag)) {
            ++rangeRequests;
            const QList<QByteArray> ab = range.mid(6).split('-');
            from = ab[0].toLongLong();
            if (ab.size() > 1 && !ab[1].isEmpty())
                to = qMin(to, ab[1].toLongLong());
            partial = true;
        }
        out = partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
        out += "Content-Type: application/octet-stream\r\nETag: " + etag + "\r\n";
        if (ranges)
            out += "Accept-Ranges: bytes\r\n";
        if (!disposition.isEmpty())
            out += "Content-Disposition: " + disposition + "\r\n";
        if (partial)
            out += "Content-Range: bytes " + QByteArray::number(from) + "-" + QByteArray::number(to) + "/" + QByteArray::number(total) + "\r\n";
        out += "Content-Length: " + QByteArray::number(to - from + 1) + "\r\nConnection: close\r\n\r\n";
        s->write(out);
        s->write(body.constData() + from, to - from + 1);
        s->disconnectFromHost();
    }

    QHash<QTcpSocket *, QByteArray> buffer_;
};

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

class DownloadEngineTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir root_;
    QNetworkAccessManager nam_;
    TestServer server_;

    dl::Task cur(DownloadEngine &e, const QString &id) { return e.task(id).value(); }
    bool state(DownloadEngine &e, const QString &id, dl::State s) { return e.task(id) && e.task(id)->state == s; }

private slots:
    void initTestCase()
    {
        QVERIFY(root_.isValid());
        QVERIFY(server_.listen(QHostAddress::LocalHost));
    }

    void init()
    {
        server_.body = makeBody(3 * 1024 * 1024 + 123, 7);
        server_.etag = "\"v1\"";
        server_.disposition.clear();
        server_.ranges = true;
        server_.status = 200;
        server_.requests = server_.rangeRequests = 0;
    }

    void rejectsNonHttp()
    {
        DownloadEngine e(&nam_, root_.path() + "/r0", {});
        QVERIFY(e.add(QUrl("file:///etc/passwd")).isEmpty());
        QVERIFY(e.add(QUrl("ftp://example.com/a")).isEmpty());
        QVERIFY(e.add(QUrl("javascript:alert(1)")).isEmpty());
        QCOMPARE(e.tasks().size(), 0);
    }

    void parallelPartsDownload()
    {
        DownloadEngine e(&nam_, root_.path() + "/r1", {});
        dl::Config c;
        c.parts = 4;
        e.setConfig(c);
        const QString id = e.add(server_.url("big.bin"));
        QVERIFY(!id.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(state(e, id, dl::State::Completed), 15000);
        const dl::Task t = cur(e, id);
        QVERIFY(t.acceptRanges);
        QCOMPARE(t.chunks.size(), 4);
        QCOMPARE(t.total, server_.body.size());
        QCOMPARE(readAll(t.location), server_.body);
        QVERIFY(t.location.contains("/Other/"));
        QVERIFY(!QFileInfo::exists(t.location + ".dmupart"));
        QVERIFY(server_.rangeRequests >= 5);  // розвідка + 4 частини
    }

    void singleStreamWithoutRangeSupport()
    {
        server_.ranges = false;
        server_.body = makeBody(1024 * 1024 + 5, 3);
        DownloadEngine e(&nam_, root_.path() + "/r2", {});
        const QString id = e.add(server_.url("plain.dat"));
        QTRY_VERIFY_WITH_TIMEOUT(state(e, id, dl::State::Completed), 15000);
        const dl::Task t = cur(e, id);
        QVERIFY(!t.acceptRanges);
        QVERIFY(t.chunks.isEmpty());
        QCOMPARE(readAll(t.location), server_.body);
    }

    void autoSortAndContentDisposition()
    {
        server_.body = makeBody(2000, 1);
        server_.disposition = "attachment; filename=\"photo.png\"";
        DownloadEngine e(&nam_, root_.path() + "/r3", {});
        const QString id = e.add(server_.url("download?id=5"));
        QTRY_VERIFY_WITH_TIMEOUT(state(e, id, dl::State::Completed), 10000);
        const dl::Task t = cur(e, id);
        QCOMPARE(t.fileName, QString("photo.png"));
        QVERIFY2(t.location.endsWith("/Images/photo.png"), qPrintable(t.location));
        QCOMPARE(t.category, dl::Category::Images);

        // Те саме ім'я: другий файл отримує суфікс, а не перезаписує перший.
        const QString id2 = e.add(server_.url("download?id=6"));
        QTRY_VERIFY_WITH_TIMEOUT(state(e, id2, dl::State::Completed), 10000);
        QVERIFY2(cur(e, id2).location.endsWith("/Images/photo (1).png"), qPrintable(cur(e, id2).location));

        // Без автосортування файл лежить у корені.
        dl::Config c;
        c.autoSort = false;
        e.setConfig(c);
        const QString id3 = e.add(server_.url("download?id=7"));
        QTRY_VERIFY_WITH_TIMEOUT(state(e, id3, dl::State::Completed), 10000);
        QCOMPARE(QFileInfo(cur(e, id3).location).absolutePath(), QFileInfo(root_.path() + "/r3/x").absolutePath());
    }

    void httpErrorFailsTask()
    {
        server_.status = 404;
        DownloadEngine e(&nam_, root_.path() + "/r4", {});
        const QString id = e.add(server_.url("missing.bin"));
        QTRY_VERIFY_WITH_TIMEOUT(state(e, id, dl::State::Failed), 10000);
        QVERIFY2(cur(e, id).error.contains("404"), qPrintable(cur(e, id).error));
    }

    void queueRespectsConcurrency()
    {
        server_.body = makeBody(600 * 1024, 2);
        DownloadEngine e(&nam_, root_.path() + "/r5", {});
        dl::Config c;
        c.concurrent = 1;
        e.setConfig(c);
        const QString a = e.add(server_.url("a.bin"));
        const QString b = e.add(server_.url("b.bin"));
        const QString d = e.add(server_.url("c.bin"));
        QCOMPARE(cur(e, a).state, dl::State::Running);
        QCOMPARE(cur(e, b).state, dl::State::Queued);
        QCOMPARE(cur(e, d).state, dl::State::Queued);
        QTRY_VERIFY_WITH_TIMEOUT(state(e, a, dl::State::Completed) && state(e, b, dl::State::Completed)
                                     && state(e, d, dl::State::Completed), 20000);
        QCOMPARE(readAll(cur(e, d).location), server_.body);
    }

    void speedLimitIsApplied()
    {
        server_.body = makeBody(1024 * 1024, 4);
        DownloadEngine e(&nam_, root_.path() + "/r6", {});
        dl::Config c;
        c.limitKbps = 512;  // 1 МБ при 512 КБ/с — близько 2 секунд
        e.setConfig(c);
        QElapsedTimer timer;
        timer.start();
        const QString id = e.add(server_.url("slow.bin"));
        QTRY_VERIFY_WITH_TIMEOUT(state(e, id, dl::State::Completed), 20000);
        QVERIFY2(timer.elapsed() > 1200, qPrintable(QString::number(timer.elapsed())));
        QCOMPARE(readAll(cur(e, id).location), server_.body);
    }

    void pauseAndResumeKeepsProgress()
    {
        server_.body = makeBody(1536 * 1024, 5);
        DownloadEngine e(&nam_, root_.path() + "/r7", {});
        dl::Config c;
        c.limitKbps = 1024;
        e.setConfig(c);
        const QString id = e.add(server_.url("pr.bin"));
        QTRY_VERIFY_WITH_TIMEOUT(cur(e, id).received() > 150 * 1024, 10000);
        e.pause(id);
        QCOMPARE(cur(e, id).state, dl::State::Paused);
        const qint64 atPause = cur(e, id).received();
        QVERIFY(atPause < server_.body.size());
        QTest::qWait(300);
        QCOMPARE(cur(e, id).received(), atPause);  // після паузи дані не надходять

        e.resume(id);
        QTRY_VERIFY_WITH_TIMEOUT(state(e, id, dl::State::Completed), 20000);
        QCOMPARE(readAll(cur(e, id).location), server_.body);
    }

    void changedFileOnServerRestartsDownload()
    {
        server_.body = makeBody(1536 * 1024, 6);
        DownloadEngine e(&nam_, root_.path() + "/r8", {});
        dl::Config c;
        c.limitKbps = 1024;
        e.setConfig(c);
        const QString id = e.add(server_.url("chg.bin"));
        QTRY_VERIFY_WITH_TIMEOUT(cur(e, id).received() > 150 * 1024, 10000);
        e.pause(id);

        server_.body = makeBody(1536 * 1024, 99);  // інший вміст і новий ETag
        server_.etag = "\"v2\"";
        e.resume(id);
        QTRY_VERIFY_WITH_TIMEOUT(state(e, id, dl::State::Completed), 25000);
        QCOMPARE(readAll(cur(e, id).location), server_.body);  // без суміші старих і нових байтів
    }

    void cancelRemovesPartFile()
    {
        server_.body = makeBody(2 * 1024 * 1024, 8);
        DownloadEngine e(&nam_, root_.path() + "/r9", {});
        dl::Config c;
        c.limitKbps = 512;
        e.setConfig(c);
        const QString id = e.add(server_.url("cc.bin"));
        QTRY_VERIFY_WITH_TIMEOUT(cur(e, id).received() > 50 * 1024, 10000);
        const QString part = cur(e, id).location + ".dmupart";
        QVERIFY(QFileInfo::exists(part));
        e.cancel(id);
        QCOMPARE(cur(e, id).state, dl::State::Cancelled);
        QVERIFY(!QFileInfo::exists(part));
        QVERIFY(e.remove(id, true));
        QVERIFY(!e.task(id));
    }

    void interruptedSessionResumesAfterRestart()
    {
        server_.body = makeBody(1536 * 1024, 11);
        const QString state_ = root_.path() + "/state10.json";
        QString id;
        qint64 before = 0;
        {
            DownloadEngine a(&nam_, root_.path() + "/r10", state_);
            dl::Config c;
            c.limitKbps = 1024;
            a.setConfig(c);
            id = a.add(server_.url("rs.bin"));
            QTRY_VERIFY_WITH_TIMEOUT(cur(a, id).received() > 150 * 1024, 10000);
            before = cur(a, id).received();
        }  // "аварійне" закриття: деструктор зберігає стан
        DownloadEngine b(&nam_, root_.path() + "/r10", state_);
        b.load();
        QVERIFY(b.task(id));
        QCOMPARE(cur(b, id).state, dl::State::Paused);
        QVERIFY(cur(b, id).received() >= before / 2);
        b.resume(id);
        QTRY_VERIFY_WITH_TIMEOUT(state(b, id, dl::State::Completed), 25000);
        QCOMPARE(readAll(cur(b, id).location), server_.body);
    }
    void listUpdaterDownloadsFailsAndQueues()
    {
        TestServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        server.body = "||ads.example^\n##.banner\n";
        ListUpdater updater;
        updater.setAllowLoopbackHttp(true);
        QSignalSpy done(&updater, &ListUpdater::finished);
        updater.fetch("a", server.url("list.txt"));
        updater.fetch("b", server.url("again.txt"));  // queued behind the first
        QVERIFY(updater.isBusy());
        QTRY_COMPARE(done.count(), 2);
        QCOMPARE(done.at(0).at(0).toString(), QString("a"));
        QVERIFY(done.at(0).at(1).toBool());
        QCOMPARE(done.at(0).at(2).toByteArray(), server.body);
        QCOMPARE(done.at(1).at(0).toString(), QString("b"));
        QVERIFY(done.at(1).at(1).toBool());
        QTRY_VERIFY(!updater.isBusy());

        done.clear();
        server.status = 404;
        updater.fetch("c", server.url("missing.txt"));
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(!done.at(0).at(1).toBool());
        QVERIFY(done.at(0).at(2).toByteArray().isEmpty());
        QVERIFY(done.at(0).at(3).toString().contains("404"));

        done.clear();
        server.status = 200;
        server.body = QByteArray(5000, 'x');
        updater.setMaxBytes(1000);  // oversized lists are cut off
        updater.fetch("d", server.url("big.txt"));
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(!done.at(0).at(1).toBool());
        QVERIFY(done.at(0).at(3).toString().contains("завеликий"));

        done.clear();
        server.body.clear();
        updater.setMaxBytes(ListUpdater::DefaultMaxBytes);
        updater.fetch("e", server.url("empty.txt"));
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(!done.at(0).at(1).toBool());

        done.clear();
        server.close();  // nobody is listening any more
        updater.fetch("f", QUrl("http://127.0.0.1:1/x"));
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 20000);
        QVERIFY(!done.at(0).at(1).toBool());

        // without the test switch only public https addresses are fetched; the answer still arrives
        ListUpdater strict;
        QSignalSpy refused(&strict, &ListUpdater::finished);
        strict.fetch("g", QUrl("http://127.0.0.1:80/x"));
        strict.fetch("h", QUrl("https://192.168.0.1/x"));
        strict.fetch("i", QUrl("file:///etc/passwd"));
        QTRY_COMPARE(refused.count(), 3);
        for (int i = 0; i < 3; ++i) QVERIFY(!refused.at(i).at(1).toBool());
        QVERIFY(!strict.isBusy());
    }

};

QTEST_MAIN(DownloadEngineTest)
#include "test_download_engine.moc"
