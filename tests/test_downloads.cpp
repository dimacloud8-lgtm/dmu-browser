#include "core/downloads.h"
#include "net/cookie_header.h"

#include <QDateTime>
#include <QtTest>

using namespace dmu::dl;

namespace {
Task task(const QString &id, qint64 at, State state = State::Queued)
{
    Task t;
    t.id = id;
    t.url = "https://example.com/" + id;
    t.fileName = id + ".bin";
    t.mime = "application/octet-stream";
    t.createdAt = at;
    t.state = state;
    return t;
}
} // namespace

class DownloadsTest : public QObject
{
    Q_OBJECT

private slots:
    void plannerCoversEveryByteWithoutGaps()
    {
        for (const qint64 total : {1LL, 1000LL, 524288LL, 1000003LL, 99999999LL}) {
            for (const int parts : {1, 3, 8, 99}) {
                const QList<Chunk> chunks = ChunkPlanner::plan(total, parts);
                QCOMPARE(chunks.first().start, 0);
                QCOMPARE(chunks.last().end, total - 1);
                qint64 sum = 0;
                for (int i = 0; i < chunks.size(); ++i) {
                    sum += chunks[i].length();
                    if (i > 0)
                        QCOMPARE(chunks[i - 1].end + 1, chunks[i].start);
                }
                QCOMPARE(sum, total);
                QVERIFY(chunks.size() <= Config::MaxParts);
                QVERIFY(chunks.size() <= qMax(parts, 1));
            }
        }
    }

    void plannerKeepsSmallFilesInOnePart()
    {
        QCOMPARE(ChunkPlanner::plan(100000, 8).size(), 1);
        QCOMPARE(ChunkPlanner::plan(1100000, 8).size(), 2);
        QVERIFY(ChunkPlanner::plan(-1, 4).isEmpty());
    }

    void taskProgress()
    {
        Task t = task("a", 1, State::Running);
        t.total = 100;
        t.chunks = {Chunk{0, 49, 30}, Chunk{50, 99, 20}};
        t.speedBps = 10;
        QCOMPARE(t.received(), 50);
        QVERIFY(qAbs(t.fraction() - 0.5) < 0.001);
        QCOMPARE(t.etaSeconds(), 5);
        QCOMPARE(task("b", 1).fraction(), -1.0);
        QCOMPARE(task("c", 1, State::Completed).fraction(), 1.0);
    }

    void schedulerRespectsConcurrencyAndOrder()
    {
        const QList<Task> tasks{task("c", 3), task("a", 1), task("b", 2), task("r", 0, State::Running)};
        QCOMPARE(Scheduler::nextToStart(tasks, 3), (QStringList{"a", "b"}));
        QVERIFY(Scheduler::nextToStart(tasks, 1).isEmpty());
        QCOMPARE(Scheduler::nextToStart(tasks, 99), (QStringList{"a", "b", "c"}));
    }

    void limiterSpacesReadsAndIsIdleWithoutLimit()
    {
        qint64 now = 0;
        SpeedLimiter limiter([&now] { return now; });
        QCOMPARE(limiter.reserve(1000), 0);  // ліміту немає
        limiter.setBytesPerSecond(1000);
        QCOMPARE(limiter.reserve(1000), 0);  // перший слот: одразу
        QCOMPARE(limiter.reserve(1000), 1'000'000'000LL);  // другий: через секунду
        now = 5'000'000'000LL;
        QCOMPARE(limiter.reserve(500), 0);  // після простою черги немає
        QCOMPARE(limiter.reserve(10), 500'000'000LL);
    }

    void categoriesByExtensionThenMime()
    {
        QCOMPARE(categoryOf("a.JPG", {}), Category::Images);
        QCOMPARE(categoryOf("a.tar.gz", {}), Category::Archives);
        QCOMPARE(categoryOf("setup.exe", "application/octet-stream"), Category::Apps);
        QCOMPARE(categoryOf("noext", "video/mp4; codecs=x"), Category::Video);
        QCOMPARE(categoryOf("file", "application/pdf"), Category::Documents);
        QCOMPARE(categoryOf("file", "application/octet-stream"), Category::Other);
        QCOMPARE(categoryOf(".hidden", {}), Category::Other);
    }

    void headerParsing()
    {
        QCOMPARE(Headers::totalFromContentRange("bytes 0-0/12345"), 12345);
        QCOMPARE(Headers::totalFromContentRange("bytes 0-0/*"), -1);
        QCOMPARE(Headers::totalFromContentRange({}), -1);
        QCOMPARE(Headers::validator("\"abc\"", "Mon"), QString("\"abc\""));
        QCOMPARE(Headers::validator("W/\"weak\"", "Mon"), QString("Mon"));
        QCOMPARE(Headers::validator({}, {}), QString());
        QCOMPARE(Headers::fileNameFromDisposition("attachment; filename=\"a b.pdf\""), QString("a b.pdf"));
        QCOMPARE(Headers::fileNameFromDisposition("attachment; filename*=UTF-8''%D1%84%D0%B0%D0%B9%D0%BB.txt"),
                 QString::fromUtf8("файл.txt"));
        QCOMPARE(Headers::fileNameFromDisposition("attachment; filename=\"../../etc/passwd\""), QString("passwd"));
        QVERIFY(Headers::fileNameFromDisposition("inline").isEmpty());
    }

    void storeRoundTripAndInterruptedTasksBecomePaused()
    {
        Store s;
        Task a = task("a", 10, State::Running);
        a.total = 100;
        a.acceptRanges = true;
        a.chunks = {Chunk{0, 49, 30}, Chunk{50, 99, 10}};
        Task b = task("b", 20, State::Completed);
        b.fileName = "x.zip";
        b.category = Category::Archives;
        Task mem = task("m", 30);
        mem.persist = false;
        s.put(a);
        s.put(b);
        s.put(mem);

        const Store loaded = Store::fromJson(s.toJson());
        QCOMPARE(loaded.size(), 2);  // непостійні записи не зберігаються
        const Task la = *loaded.get("a");
        QCOMPARE(la.state, State::Paused);
        QCOMPARE(la.received(), 40);
        QVERIFY(la.acceptRanges);
        QCOMPARE(loaded.get("b")->state, State::Completed);
        QCOMPARE(loaded.get("b")->category, Category::Archives);
        QCOMPARE(loaded.all().first().id, QString("b"));  // новіші першими
    }

    void storeRejectsHostileRecords()
    {
        const QByteArray json =
            "{\"v\":1,\"tasks\":["
            "{\"id\":\"../evil\",\"url\":\"https://a.com/x\",\"state\":\"queued\",\"name\":\"n\"},"
            "{\"id\":\"ok1\",\"url\":\"file:///etc/passwd\",\"state\":\"queued\",\"name\":\"n\"},"
            "{\"id\":\"ok2\",\"url\":\"https://a.com/x\",\"state\":\"bogus\",\"name\":\"n\"},"
            "{\"id\":\"ok3\",\"url\":\"https://a.com/x\",\"state\":\"paused\",\"name\":\"..\\\\..\\\\w.exe\","
            "\"chunks\":[{\"s\":5,\"e\":2,\"d\":1},{\"s\":0,\"e\":99,\"d\":999}]}]}";
        const QList<Task> all = Store::fromJson(json).all();
        QCOMPARE(all.size(), 1);
        QCOMPARE(all[0].id, QString("ok3"));
        QVERIFY(!all[0].fileName.contains('/') && !all[0].fileName.contains('\\'));
        QCOMPARE(all[0].chunks.size(), 1);
        QCOMPARE(all[0].chunks[0].done, 100);  // обмежено довжиною частини
        QVERIFY(Store::fromJson("not json").all().isEmpty());
    }

    void storeTrimsOldestFinishedAndClearsFinished()
    {
        Store s;
        for (int i = 0; i < Store::MaxTasks + 5; ++i)
            s.put(task(QString::number(i), i, State::Completed));
        QCOMPARE(s.size(), Store::MaxTasks);
        QVERIFY(!s.get("0"));
        s.put(task("run", 9999, State::Running));
        QCOMPARE(s.clearFinished().size(), Store::MaxTasks - 1);  // один завершений витіснено новим записом
        QCOMPARE(s.size(), 1);
        QVERIFY(s.get("run"));
    }


    void cookieHeaderFollowsRfc6265()
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const auto make = [&](const QString &name, const QString &value, const QString &domain, const QString &path,
                              bool secure = false, qint64 expires = 0) {
            QNetworkCookie c(name.toUtf8(), value.toUtf8());
            c.setDomain(domain);
            c.setPath(path);
            c.setSecure(secure);
            if (expires)
                c.setExpirationDate(QDateTime::fromMSecsSinceEpoch(expires));
            return c;
        };
        const QList<QNetworkCookie> jar{
            make("host", "1", "www.example.com", "/"),           // host-only
            make("dom", "2", ".example.com", "/"),               // доменний
            make("deep", "3", ".example.com", "/files"),         // довший шлях
            make("sec", "4", ".example.com", "/", true),         // лише https
            make("old", "5", ".example.com", "/", false, now - 1000),
            make("other", "6", ".evil.com", "/"),
            make("lookalike", "7", "ample.com", "/"),            // не суфікс за межею крапки
        };
        const QByteArray https = dmu::cookieHeaderFor(QUrl("https://www.example.com/files/a.zip"), jar, now);
        QCOMPARE(https, QByteArray("deep=3; host=1; dom=2; sec=4"));
        QCOMPARE(dmu::cookieHeaderFor(QUrl("http://www.example.com/files/a.zip"), jar, now), QByteArray("deep=3; host=1; dom=2"));
        // Піддомен бачить лише доменні cookie.
        QCOMPARE(dmu::cookieHeaderFor(QUrl("https://cdn.example.com/x"), jar, now), QByteArray("dom=2; sec=4"));
        // Шлях збігається за межею сегмента: /filesystem не під /files.
        QCOMPARE(dmu::cookieHeaderFor(QUrl("https://www.example.com/filesystem"), jar, now), QByteArray("host=1; dom=2; sec=4"));
        QVERIFY(dmu::cookieHeaderFor(QUrl("https://unrelated.org/"), jar, now).isEmpty());
        QVERIFY(dmu::cookieHeaderFor(QUrl(), jar, now).isEmpty());
    }

    void formatting()
    {
        QCOMPARE(Format::size(-1), QString("?"));
        QCOMPARE(Format::size(512), QString::fromUtf8("512 Б"));
        QCOMPARE(Format::size(2048), QString::fromUtf8("2 КБ"));
        QCOMPARE(Format::size(3 * 1048576), QString::fromUtf8("3.0 МБ"));
        QCOMPARE(Format::eta(75), QString::fromUtf8("1 хв 15 с"));
        QCOMPARE(Format::eta(7260), QString::fromUtf8("2 год 1 хв"));
        QVERIFY(Format::eta(-1).isEmpty());
    }
};

QTEST_GUILESS_MAIN(DownloadsTest)
#include "test_downloads.moc"
