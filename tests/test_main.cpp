#include "core/app_info.h"
#include "core/file_utils.h"
#include "core/instance_channel.h"
#include "core/reader.h"
#include "core/translate.h"
#include "data/permission_store.h"
#include "data/time_range.h"
#include "extensions/extension.h"
#include "extensions/extension_store.h"
#include "core/launch_options.h"
#include "core/containers.h"
#include "core/reading_stats.h"
#include "core/subtitles.h"
#include "core/video.h"
#include "core/video_library.h"
#include <QStringConverter>
#include "core/webapp.h"
#include "core/policy.h"
#include "core/settings.h"
#include "core/url_utils.h"
#include "data/url_record_store.h"
#include "data/zoom_store.h"
#include "net/filter_interceptor.h"
#include "net/text_translator.h"
#include "net/tor_manager.h"
#include "ui/start_page.h"

#include <QFile>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <atomic>
#include <thread>

using namespace dmu;


// Stands in for translate.googleapis.com: answers with the lines upper-cased.
struct MockTranslateServer {
    enum Mode { Normal, MergeLines, TooManyRequests };
    QTcpServer server;
    Mode mode{Normal};
    int requests{0};

    MockTranslateServer()
    {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { handle(socket); });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    QUrl endpoint() const { return QUrl(QString("http://127.0.0.1:%1/translate_a/single?tl=uk").arg(server.serverPort())); }

    void handle(QTcpSocket *socket)
    {
        QByteArray data = socket->property("buffer").toByteArray() + socket->readAll();
        socket->setProperty("buffer", data);
        const qsizetype headerEnd = data.indexOf("\r\n\r\n");
        if (headerEnd < 0) return;
        const qsizetype lengthAt = data.toLower().indexOf("content-length:");
        const int length = lengthAt < 0 ? 0 : data.mid(lengthAt + 15, data.indexOf("\r\n", lengthAt) - lengthAt - 15).trimmed().toInt();
        if (data.size() < headerEnd + 4 + length) return;
        socket->setProperty("buffer", QByteArray());
        ++requests;

        if (mode == TooManyRequests) {
            socket->write("HTTP/1.1 429 Too Many Requests\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        const QByteArray body = data.mid(headerEnd + 4);
        const QString text = QUrl::fromPercentEncoding(body.mid(2));  // strip "q="
        const QStringList lines = text.split('\n');
        QString segments;
        if (mode == MergeLines && lines.size() > 1) {  // a "translator" that glues the lines together
            segments = "[\"" + lines.join(' ').toUpper() + "\",\"x\"]";
        } else {
            QStringList parts;
            for (int i = 0; i < lines.size(); ++i) {
                parts << "[\"" + lines.at(i).toUpper() + (i + 1 < lines.size() ? "\\n" : "") + "\",\"x\"]";
            }
            segments = parts.join(',');
        }
        const QByteArray json = ("[[" + segments + "],null,\"en\"]").toUtf8();
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                      + QByteArray::number(json.size()) + "\r\n\r\n" + json);
        socket->disconnectFromHost();
    }
};

class DmuTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- launch options
    void profileNameValidation()
    {
        QVERIFY(isValidProfileName("work_1-a"));
        QVERIFY(!isValidProfileName("../evil"));
        QVERIFY(!isValidProfileName(""));
        QVERIFY(!isValidProfileName(QString(33, 'a')));
    }
    void endpointValidation()
    {
        QVERIFY(isValidSocksEndpoint("127.0.0.1:9050"));
        QVERIFY(isValidSocksEndpoint("[::1]:9150"));
        QVERIFY(!isValidSocksEndpoint("127.0.0.1:9050 --no-sandbox"));
        QVERIFY(!isValidSocksEndpoint("host:70000"));
        QVERIFY(!isValidSocksEndpoint("host"));
    }
    void parseRejectsInjection()
    {
        const auto o = parseLaunchOptions({"--tor", "--tor-socks=1.2.3.4:1 --x", "--profile=../a"});
        QVERIFY(o.tor);
        QCOMPARE(o.socksEndpoint, QString("127.0.0.1:9050"));
        QCOMPARE(o.profile, QString("default"));
        QCOMPARE(o.warnings.size(), 2);
    }
    void torFlagsKeepRuleAsSingleToken()
    {
        LaunchOptions o;
        o.tor = true;
        const QStringList flags = buildChromiumFlags(o);
        QVERIFY(flags.contains("--host-resolver-rules=MAP * ~NOTFOUND , EXCLUDE localhost"));
        QVERIFY(flags.contains("--proxy-server=socks5://127.0.0.1:9050"));
        QVERIFY(!buildChromiumFlags(LaunchOptions{}).join(' ').contains("proxy-server"));
    }

    // ---- urls
    void userInput_data()
    {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("expected");
        QTest::newRow("domain") << "example.com" << "http://example.com";
        QTest::newRow("https") << "https://example.com/a?b=1" << "https://example.com/a?b=1";
        QTest::newRow("localhost") << "localhost:3000" << "http://localhost:3000";
        QTest::newRow("ip") << "192.168.0.1" << "http://192.168.0.1";
        QTest::newRow("word->search") << "hello" << "https://www.google.com.ua/search?q=hello";
        QTest::newRow("spaces->search") << "a b" << "https://www.google.com.ua/search?q=a%20b";
        QTest::newRow("javascript") << "javascript:alert(1)"
                                    << "https://www.google.com.ua/search?q=javascript%3Aalert%281%29";
        QTest::newRow("file") << "file:///etc/passwd"
                              << "https://www.google.com.ua/search?q=file%3A%2F%2F%2Fetc%2Fpasswd";
        QTest::newRow("data") << "data:text/html,x"
                              << "https://www.google.com.ua/search?q=data%3Atext%2Fhtml%2Cx";
        QTest::newRow("shortcut-yt") << "yt: котики"
                                     << "https://www.youtube.com/results?search_query=%D0%BA%D0%BE%D1%82%D0%B8%D0%BA%D0%B8";
        QTest::newRow("shortcut-ddg") << "ddg:hello world"
                                      << "https://duckduckgo.com/?q=hello%20world";
        QTest::newRow("unknown-shortcut") << "zz: a" << "https://www.google.com.ua/search?q=zz%3A%20a";
        QTest::newRow("not-a-shortcut-url") << "g://x" << "https://www.google.com.ua/search?q=g%3A%2F%2Fx";
    }
    void userInput()
    {
        QFETCH(QString, input);
        QFETCH(QString, expected);
        QCOMPARE(url::fromUserInput(input, {}).toString(QUrl::FullyEncoded), expected);
    }
    void searchTemplateValidation()
    {
        QVERIFY(url::isValidSearchTemplate("https://x.com/?q={query}"));
        QVERIFY(!url::isValidSearchTemplate("http://x.com/?q={query}"));
        QVERIFY(!url::isValidSearchTemplate("https://x.com/"));
        QVERIFY(!url::isValidSearchTemplate("https://x.com/?q={query}{query}"));
    }
    void schemes()
    {
        QVERIFY(url::isMainFrameSchemeAllowed(QUrl("https://a.b")));
        QVERIFY(!url::isMainFrameSchemeAllowed(QUrl("file:///x")));
        QVERIFY(!url::isMainFrameSchemeAllowed(QUrl("ftp://a.b")));
        QVERIFY(url::isExternalScheme(QUrl("mailto:a@b.c")));
    }
    void hostSuffixMatching()
    {
        const QSet<QString> set{"example.com"};
        QVERIFY(url::hostInSet("a.b.example.com", set));
        QVERIFY(url::hostInSet("example.com", set));
        QVERIFY(!url::hostInSet("notexample.com", set));
    }
    void idnShownAsPunycode()
    {
        const QUrl u(QString::fromUtf8("https://аррӏе.com/"));
        QVERIFY(url::displayText(u).contains("xn--"));
        QCOMPARE(url::displayText(QUrl("https://example.com/")), QString("https://example.com/"));
    }
    void securityLevels()
    {
        using L = url::SecurityLevel;
        QCOMPARE(url::securityLevel(QUrl("https://example.com")), L::Secure);
        QCOMPARE(url::securityLevel(QUrl("http://example.com")), L::NotSecure);
        QCOMPARE(url::securityLevel(QUrl("http://localhost:3000")), L::Local);
        QCOMPARE(url::securityLevel(QUrl("http://192.168.1.5/")), L::Local);
        QCOMPARE(url::securityLevel(QUrl("about:blank")), L::Internal);
    }
    void localHostsNotUpgraded()
    {
        QVERIFY(url::isLocalOrPrivateHost("intranet"));
        QVERIFY(url::isLocalOrPrivateHost("127.0.0.1"));
        QVERIFY(url::isLocalOrPrivateHost("printer.local"));
        QVERIFY(!url::isLocalOrPrivateHost("example.com"));
    }

    // ---- files
    void sanitizeNames()
    {
        QCOMPARE(sanitizeFileName("../../evil.exe"), QString("evil.exe"));
        QCOMPARE(sanitizeFileName("C:\\x\\a:b?.txt"), QString("a_b_.txt"));
        QCOMPARE(sanitizeFileName(""), QString("download"));
        QCOMPARE(sanitizeFileName("CON.txt"), QString("_CON.txt"));
        QVERIFY(sanitizeFileName(QString(500, 'a') + ".pdf").size() <= 200);
        QVERIFY(isDangerousFileName("setup.EXE"));
        QVERIFY(!isDangerousFileName("photo.png"));
    }
    void uniquePath()
    {
        QTemporaryDir dir;
        QFile(dir.filePath("a.txt")).open(QIODevice::WriteOnly);
        QCOMPARE(QFileInfo(uniqueFilePath(dir.path(), "a.txt")).fileName(), QString("a (1).txt"));
        QCOMPARE(QFileInfo(uniqueFilePath(dir.path(), "b.txt")).fileName(), QString("b.txt"));
    }

    // ---- policy
    void policyParsing()
    {
        QString error;
        const auto p = parsePolicy("{\"homepage\":\"https://intra.corp\",\"httpsOnly\":true, \"allowTor\":false,\"blockedDomains\":[\"Facebook.com\"],\"allowOnlyDomains\":[\"corp.com\"]}", &error);
        QVERIFY2(p.has_value(), qPrintable(error));
        QVERIFY(!p->allowTor);
        QVERIFY(p->httpsOnly.value());
        QVERIFY(!isNavigationAllowed(*p, QUrl("https://www.facebook.com")));
        QVERIFY(isNavigationAllowed(*p, QUrl("https://a.corp.com")));
        QVERIFY(!isNavigationAllowed(*p, QUrl("https://other.org")));
    }
    void policyRejectsBadInput()
    {
        QString error;
        QVERIFY(!parsePolicy("{not json", &error));
        QVERIFY(!parsePolicy("{\"allowTor\":\"no\"}", &error));
        QVERIFY(!parsePolicy("{\"homepage\":\"javascript:alert(1)\"}", &error));
        QVERIFY(!parsePolicy("{\"searchEngine\":\"http://x/{query}\"}", &error));
    }
    void policyOverridesSettings()
    {
        Policy p;
        p.httpsOnly = true;
        p.homepage = "https://corp";
        Settings s;
        s.httpsOnly = false;
        s.httpsExceptions = {"a.com"};
        const Settings e = applyPolicy(s, p);
        QVERIFY(e.httpsOnly);
        QVERIFY(e.httpsExceptions.isEmpty());
        QCOMPARE(e.homepage, QString("https://corp"));
        const Settings back = withoutPolicyFields(e, s, p);
        QVERIFY(!back.httpsOnly);
    }
    void missingPolicyIsPermissive()
    {
        const auto r = loadPolicy("/nonexistent/policy.json");
        QVERIFY(!r.fileFound);
        QVERIFY(r.error.isEmpty());
        QVERIFY(r.policy.allowTor);
    }
    void settingsRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("s.ini");
        Settings s;
        s.homepage = "https://a.com";
        s.httpsOnly = false;
        s.httpsExceptions = {"Intranet.Corp"};
        QVERIFY(saveSettings(path, s));
        const Settings l = loadSettings(path);
        QCOMPARE(l.homepage, s.homepage);
        QVERIFY(!l.httpsOnly);
        QCOMPARE(l.httpsExceptions, QStringList{"intranet.corp"});
    }

    // ---- filter
    void hostLineParsing()
    {
        using F = FilterInterceptor;
        QCOMPARE(F::parseHostLine("0.0.0.0 ads.example.com tracker.example.org # c"),
                 (QStringList{"ads.example.com", "tracker.example.org"}));
        QCOMPARE(F::parseHostLine("*.Example.com"), QStringList{"example.com"});
        QCOMPARE(F::parseHostLine(QString::fromUtf8("пошта.укр")), QStringList{"xn--80a1acn3a.xn--j1amh"});
        QVERIFY(F::parseHostLine("# only comment").isEmpty());
        QVERIFY(F::parseHostLine("not a host!").isEmpty());
        QVERIFY(F::parseHostLine("127.0.0.1 localhost").isEmpty());

        // Adblock-style whole-domain rules
        QCOMPARE(F::parseHostLine("||ads.example.com^"), QStringList{"ads.example.com"});
        QCOMPARE(F::parseHostLine("||Tracker.Example.org^$third-party"), QStringList{"tracker.example.org"});
        QVERIFY(F::parseHostLine("||example.com/banner/ad.js").isEmpty());     // path rule
        QVERIFY(F::parseHostLine("||example.com^$script").isEmpty());          // partial rule
        QVERIFY(F::parseHostLine("||example.com^$domain=other.com").isEmpty());
        QVERIFY(F::parseHostLine("@@||example.com^").isEmpty());               // exception
        QVERIFY(F::parseHostLine("||example.com##.banner").isEmpty());         // cosmetic
        QVERIFY(F::parseHostLine("! Title: EasyList").isEmpty());
        QVERIFY(F::parseHostLine("[Adblock Plus 2.0]").isEmpty());
        QVERIFY(F::parseHostLine("||*.example.com^").isEmpty());
    }
    void defaultBlockListCoversKnownTrackers()
    {
        const QSet<QString> hosts = FilterInterceptor::defaultHosts();
        QVERIFY(hosts.size() > 60);
        for (const QString &host : hosts) {
            QVERIFY2(host == host.toLower() && !host.contains(' ') && host.contains('.'), qPrintable(host));
        }
        QVERIFY(hosts.contains("doubleclick.net"));
        QVERIFY(hosts.contains("mc.yandex.ru"));
        QVERIFY(!hosts.contains("google.com"));       // never block the sites themselves
        QVERIFY(!hosts.contains("translate.googleapis.com"));
    }
    void filterImportMergeAndReplace()
    {
        QTemporaryDir dir;
        QFile a(dir.filePath("a.txt"));
        QVERIFY(a.open(QIODevice::WriteOnly));
        a.write("one.example\n");
        a.write("a.one.test\n");
        a.close();
        QFile b(dir.filePath("b.txt"));
        QVERIFY(b.open(QIODevice::WriteOnly));
        b.write("b.two.test\n");
        b.close();

        FilterInterceptor f(dir.filePath("hosts.txt"), {"p.policy.test"});
        const int base = f.blockedHostCount();
        QString err;
        QVERIFY2(f.importList(dir.filePath("a.txt"), FilterInterceptor::ImportMode::Merge, &err), qPrintable(err));
        QCOMPARE(f.blockedHostCount(), base + 2);
        QVERIFY(f.importList(dir.filePath("b.txt"), FilterInterceptor::ImportMode::Merge, &err));
        QCOMPARE(f.blockedHostCount(), base + 3);
        QVERIFY(f.importList(dir.filePath("b.txt"), FilterInterceptor::ImportMode::Replace, &err));
        QCOMPARE(f.blockedHostCount(), base + 1);

        FilterInterceptor reloaded(dir.filePath("hosts.txt"), {"p.policy.test"});
        QCOMPARE(reloaded.blockedHostCount(), base + 1);
    }
    void filterRejectsOversize()
    {
        QTemporaryDir dir;
        QFile big(dir.filePath("big.txt"));
        QVERIFY(big.open(QIODevice::WriteOnly));
        big.write(QByteArray(3 * 1024 * 1024, 'a'));
        big.close();
        FilterInterceptor f(dir.filePath("hosts.txt"), {});
        QString err;
        QVERIFY(!f.importList(dir.filePath("big.txt"), FilterInterceptor::ImportMode::Merge, &err));
        QVERIFY(!err.isEmpty());
    }

    // ---- record store
    void recordStore()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("h.json");
        {
            UrlRecordStore s(path, 3);
            s.upsert(QUrl("https://a.com"), "A");
            s.upsert(QUrl("https://b.com"), "B");
            s.upsert(QUrl("https://a.com"), "");  // keeps title, moves to front
            QCOMPARE(s.records().first().title, QString("A"));
            s.upsert(QUrl("https://c.com"), "C");
            s.upsert(QUrl("https://d.com"), "D");  // evicts oldest
            QCOMPARE(s.records().size(), 3);
            QVERIFY(!s.contains(QUrl("https://b.com")));
            QCOMPARE(s.search("d.com").size(), 1);
        }
        UrlRecordStore reloaded(path, 3);
        QCOMPARE(reloaded.records().size(), 3);
        reloaded.remove(QUrl("https://d.com"));
        QCOMPARE(reloaded.records().size(), 2);
    }
    void memoryOnlyStoreWritesNothing()
    {
        QTemporaryDir dir;
        {
            UrlRecordStore s(QString(), 5);
            s.upsert(QUrl("https://a.com"), "A");
        }
        QVERIFY(QDir(dir.path()).isEmpty());
    }

    // ---- start page
    void startPageEscapesAndForm()
    {
        StartPageModel m;
        m.searchTemplate = "https://x.com/s?lang=uk&q={query}";
        m.shortcuts.append({"<script>alert(1)</script>", QUrl("https://a.com/")});
        const QString html = buildStartPageHtml(m);
        QVERIFY(!html.contains("<script>"));
        QVERIFY(html.contains("name=\"q\""));
        QVERIFY(html.contains("name=\"lang\" value=\"uk\""));
        QVERIFY(html.contains("Content-Security-Policy"));
    }
    // ---- author / branding
    void authorInfoPresent()
    {
        QVERIFY(authorLine().contains(QStringLiteral("Мартинів Д.")));
        QVERIFY(authorLine().contains(QStringLiteral("DMM_Studio Pro")));
        QVERIFY(authorLine().contains(QStringLiteral("Львів")));
        QVERIFY(authorLine().contains(QStringLiteral("2026")));
        QVERIFY(copyrightLine().startsWith(QStringLiteral("©")));
    }

    // ---- endpoint helpers
    void splitEndpoint()
    {
        QString host;
        quint16 port = 0;
        QVERIFY(splitSocksEndpoint("127.0.0.1:9050", &host, &port));
        QCOMPARE(host, QString("127.0.0.1"));
        QCOMPARE(port, quint16(9050));
        QVERIFY(splitSocksEndpoint("[::1]:9150", &host, &port));
        QCOMPARE(host, QString("::1"));
        QCOMPARE(port, quint16(9150));
        QVERIFY(!splitSocksEndpoint("bad endpoint", &host, &port));
        QVERIFY(isLoopbackHost("localhost"));
        QVERIFY(isLoopbackHost("::1"));
        QVERIFY(!isLoopbackHost("10.0.0.5"));
    }

    // ---- instance channel
    void instanceMessageRoundTrip()
    {
        const QList<QUrl> in{QUrl("https://example.com/a?b=1"), QUrl("http://example.org")};
        QCOMPARE(InstanceChannel::decode(InstanceChannel::encode(in)), in);
    }
    void instanceDecodeRejectsUnsafe()
    {
        const QByteArray message =
            R"json({"urls":["javascript:alert(1)","file:///etc/passwd","https://ok.example","data:text/html,x",42]})json";
        const QList<QUrl> out = InstanceChannel::decode(message);
        QCOMPARE(out.size(), qsizetype(1));
        QCOMPARE(out.first(), QUrl("https://ok.example"));
        QVERIFY(InstanceChannel::decode("not json").isEmpty());
        QVERIFY(InstanceChannel::decode(QByteArray(InstanceChannel::MaximumMessageBytes + 1, 'x')).isEmpty());
    }
    void instanceDecodeLimitsCount()
    {
        QList<QUrl> many;
        for (int i = 0; i < 100; ++i) many.append(QUrl(QString("https://h%1.example").arg(i)));
        QCOMPARE(InstanceChannel::decode(InstanceChannel::encode(many)).size(),
                 qsizetype(InstanceChannel::MaximumUrls));
    }
    void instanceForwardDelivers()
    {
        const QString profile = QString("test%1").arg(QCoreApplication::applicationPid());
        InstanceChannel channel;
        QVERIFY(channel.listen(profile));
        QSignalSpy spy(&channel, &InstanceChannel::urlsReceived);

        bool delivered = false;
        std::atomic<bool> finished{false};
        std::thread sender([&] {
            delivered = InstanceChannel::forward(profile, {QUrl("https://example.com")}, 3000);
            finished = true;
        });
        QVERIFY(spy.wait(4000));
        // Keep the event loop running so the acknowledgement is flushed.
        QTRY_VERIFY_WITH_TIMEOUT(finished.load(), 4000);
        sender.join();
        QVERIFY(delivered);
        QCOMPARE(spy.first().first().value<QList<QUrl>>(), QList<QUrl>{QUrl("https://example.com")});
    }
    void instanceForwardFailsWithoutServer()
    {
        QVERIFY(!InstanceChannel::forward("nobody-listens-here", {}, 200));
    }

    // ---- tor manager
    void torBootstrapParsing()
    {
        QCOMPARE(TorManager::parseBootstrapPercent("Nov 08 [notice] Bootstrapped 45% (loading_status): x"), 45);
        QCOMPARE(TorManager::parseBootstrapPercent("Bootstrapped 100% (done): Done"), 100);
        QCOMPARE(TorManager::parseBootstrapPercent("something else"), -1);
    }
    void torrcContents()
    {
        const QString torrc = QString::fromUtf8(
            TorManager::buildTorrc(9050, "C:/Users/A B/tor/data", {}, {}));
        QVERIFY(torrc.contains("SocksPort 127.0.0.1:9050"));
        QVERIFY(torrc.contains("SafeSocks 1"));
        QVERIFY(torrc.contains("ClientOnly 1"));
        QVERIFY(torrc.contains("DataDirectory \"C:/Users/A B/tor/data\""));
        QVERIFY(!torrc.contains("ControlPort"));
        QVERIFY(!torrc.contains("GeoIPFile"));
    }
    void torAutostartRules()
    {
        QTemporaryDir dir;
        QFile exe(dir.filePath("tor"));
        QVERIFY(exe.open(QIODevice::WriteOnly));
        exe.close();
        QVERIFY(TorManager::canAutostart("127.0.0.1:9050", exe.fileName()));
        QVERIFY(!TorManager::canAutostart("192.168.1.9:9050", exe.fileName()));
        QVERIFY(!TorManager::canAutostart("127.0.0.1:9050", dir.filePath("missing")));
        QVERIFY(!TorManager::canAutostart("127.0.0.1:9050", {}));
    }

#ifndef Q_OS_WIN
    void torManagerStartsFakeTor()
    {
        QTemporaryDir dir;
        const QString script = dir.filePath("tor");
        QFile file(script);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("#!/bin/sh\necho 'Nov 08 [notice] Bootstrapped 10% (conn): x'\n"
                   "echo 'Nov 08 [notice] Bootstrapped 100% (done): Done'\nsleep 30\n");
        file.close();
        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

        TorManager manager;
        QSignalSpy progress(&manager, &TorManager::progress);
        QSignalSpy ready(&manager, &TorManager::ready);
        QSignalSpy failed(&manager, &TorManager::failed);
        QVERIFY(manager.start(script, "127.0.0.1:19050", dir.filePath("work")));
        QVERIFY(ready.wait(5000));
        QVERIFY(failed.isEmpty());
        QCOMPARE(progress.size(), 2);
        QCOMPARE(progress.last().first().toInt(), 100);

        QFile torrc(dir.filePath("work/torrc"));
        QVERIFY(torrc.open(QIODevice::ReadOnly));
        QVERIFY(torrc.readAll().contains("SocksPort 127.0.0.1:19050"));
        manager.stop();
        QVERIFY(!manager.isRunning());
    }
    void torManagerReportsEarlyExit()
    {
        QTemporaryDir dir;
        const QString script = dir.filePath("tor");
        QFile file(script);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("#!/bin/sh\necho 'boom'\nexit 3\n");
        file.close();
        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

        TorManager manager;
        QSignalSpy failed(&manager, &TorManager::failed);
        QVERIFY(manager.start(script, "127.0.0.1:19051", dir.filePath("work")));
        QVERIFY(failed.wait(5000));
        QVERIFY(failed.first().first().toString().contains("boom"));
    }
#endif

    // ---- per-site zoom
    void zoomStorePersistsAndClamps()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("zoom.json");
        {
            ZoomStore store(path);
            QCOMPARE(store.zoomFor("example.com"), 1.0);
            store.setZoom("Example.COM", 1.5);
            store.setZoom("big.example", 99.0);
            store.setZoom("small.example", 0.0);
        }
        ZoomStore reloaded(path);
        QCOMPARE(reloaded.zoomFor("example.com"), 1.5);
        QCOMPARE(reloaded.zoomFor("big.example"), ZoomStore::MaximumZoom);
        QCOMPARE(reloaded.zoomFor("small.example"), ZoomStore::MinimumZoom);
        reloaded.setZoom("example.com", 1.0);  // back to default forgets the host
        QCOMPARE(ZoomStore(path).zoomFor("example.com"), 1.0);
    }
    void zoomStoreInMemoryWritesNothing()
    {
        ZoomStore store{QString()};
        store.setZoom("a.example", 2.0);
        QCOMPARE(store.zoomFor("a.example"), 2.0);
        QCOMPARE(store.size(), qsizetype(1));
    }

    void portableDataRoot()
    {
        QTemporaryDir dir;
        QCOMPARE(resolveDataRoot(dir.path(), "/std"), QString("/std"));
        QFile flag(dir.filePath("portable.flag"));
        QVERIFY(flag.open(QIODevice::WriteOnly));
        flag.close();
        QCOMPARE(resolveDataRoot(dir.path(), "/std"), dir.path() + "/data");
    }

    // ---- page translation
    void translateBatches()
    {
        QStringList texts;
        for (int i = 0; i < 10; ++i) texts << QString(100, QChar('a' + i));
        const auto batches = translate::makeBatches(texts, 350, 60);  // ~3 texts per batch
        QCOMPARE(batches.size(), 4);
        int seen = 0;
        for (const auto &batch : batches) {
            QVERIFY(batch.size() <= 3);
            for (int index : batch) QCOMPARE(index, seen++);  // order kept, nothing lost
        }
        QCOMPARE(seen, 10);
        QCOMPARE(translate::makeBatches(texts, 100000, 4).size(), 3);  // item limit
        QVERIFY(translate::makeBatches({}, 100, 10).isEmpty());
        QCOMPARE(translate::makeBatches({QString(500, 'x')}, 100, 10).size(), 1);  // oversized text goes alone
    }
    void translateRequestFormat()
    {
        QCOMPARE(translate::requestBody({"a b", "c&d"}), QByteArray("q=a%20b%0Ac%26d"));
        const QUrl url = translate::endpointUrl("uk");
        QCOMPARE(url.host(), QString("translate.googleapis.com"));
        QVERIFY(url.query().contains("tl=uk"));
        QVERIFY(url.query().contains("client=gtx"));
    }
    void translateSplitResponse()
    {
        QString detected;
        // Google returns one segment per sentence; newlines stay inside the segments.
        const QByteArray answer = QString::fromUtf8(
            "[[[\"Привіт\\n\",\"Hello\\n\",null,null,3],[\"Світ. Як справи?\",\"World. How are you?\",null,null,3]],null,\"en\"]").toUtf8();
        const auto lines = translate::splitTranslation(answer, 2, &detected);
        QVERIFY(lines.has_value());
        QCOMPARE(*lines, QStringList({"Привіт", "Світ. Як справи?"}));
        QCOMPARE(detected, QString("en"));
        QVERIFY(!translate::splitTranslation(answer, 3).has_value());  // line count mismatch
        QVERIFY(!translate::splitTranslation("not json", 1).has_value());
        QVERIFY(!translate::splitTranslation("[]", 1).has_value());
        // A trailing empty line is tolerated.
        const auto trailing = translate::splitTranslation(R"json([[["a\nb\n","x"]],null,"de"])json", 2);
        QVERIFY(trailing.has_value());
    }
    void translateScriptsAreWellFormed()
    {
        const QString apply = translate::applyScript({"x \"quoted\"", "</script>"}, "T</script>");
        QVERIFY(apply.contains("\\\"quoted\\\""));
        QVERIFY(translate::collectScript().contains("__dmuTr"));
        QVERIFY(translate::restoreScript().contains("__dmuTr"));
        QVERIFY(!translate::collectScript().contains("%1"));  // placeholder substituted
    }
    void translateLanguageDetection()
    {
        QVERIFY(translate::needsTranslation("en-US", "uk"));
        QVERIFY(!translate::needsTranslation("uk", "uk-UA"));
        QVERIFY(!translate::needsTranslation("", "uk"));
        QVERIFY(!translate::needsTranslation("x-default", "uk"));
        QCOMPARE(translate::primaryLanguage("PT_br"), QString("pt"));
        QCOMPARE(translate::languageName("uk"), QString("Українська"));
    }

    // ---- history ranges
    void historyPresets()
    {
        const QDateTime now(QDate(2026, 11, 11), QTime(15, 30));
        QVERIFY(rangeFor(HistoryPreset::AllTime, now).isUnbounded());
        const TimeRange hour = rangeFor(HistoryPreset::LastHour, now);
        QVERIFY(hour.contains(now.addSecs(-1800)));
        QVERIFY(!hour.contains(now.addSecs(-3700)));
        const TimeRange yesterday = rangeFor(HistoryPreset::Yesterday, now);
        QVERIFY(yesterday.contains(QDateTime(QDate(2026, 11, 10), QTime(23, 59))));
        QVERIFY(!yesterday.contains(QDateTime(QDate(2026, 11, 11), QTime(0, 0))));
        QVERIFY(!yesterday.contains(QDateTime(QDate(2026, 11, 9), QTime(23, 59))));
        const TimeRange month = rangeFor(HistoryPreset::ThisMonth, now);
        QVERIFY(month.contains(QDateTime(QDate(2026, 11, 1), QTime(0, 0))));
        QVERIFY(!month.contains(QDateTime(QDate(2026, 10, 31), QTime(23, 59))));
        QVERIFY(dayHeading(now.date(), now.date()).startsWith(QStringLiteral("Сьогодні")));
        QVERIFY(dayHeading(now.date().addDays(-1), now.date()).startsWith(QStringLiteral("Вчора")));
    }
    void historyRemoveBetween()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("history.json");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[{\"url\":\"https://a.example/\",\"title\":\"A\",\"time\":\"2026-11-11T10:00:00\"},"
                   "{\"url\":\"https://b.example/\",\"title\":\"B\",\"time\":\"2026-11-10T10:00:00\"},"
                   "{\"url\":\"https://c.example/\",\"title\":\"C\",\"time\":\"2026-10-01T10:00:00\"}]");
        file.close();

        UrlRecordStore store(path, 100);
        QCOMPARE(store.records().size(), qsizetype(3));
        const TimeRange october{QDateTime(QDate(2026, 10, 1), QTime(0, 0)),
                                QDateTime(QDate(2026, 11, 1), QTime(0, 0))};
        QCOMPARE(store.countBetween(october), qsizetype(1));
        QCOMPARE(store.removeBetween(october), qsizetype(1));
        QCOMPARE(store.records().size(), qsizetype(2));
        QCOMPARE(store.removeUrls({QUrl("https://a.example/"), QUrl("https://zzz.example/")}), qsizetype(1));
        QCOMPARE(store.records().first().url, QUrl("https://b.example/"));
        QCOMPARE(store.removeBetween(TimeRange{}), qsizetype(1));  // unbounded = everything
        QVERIFY(store.records().isEmpty());
    }

    // ---- extensions
    void matchPatterns_data()
    {
        QTest::addColumn<QString>("pattern");
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("matches");
        QTest::newRow("all") << "<all_urls>" << "https://a.example/x?y=1" << true;
        QTest::newRow("all-not-file") << "<all_urls>" << "file:///etc/passwd" << false;
        QTest::newRow("sub") << "https://*.example.com/*" << "https://www.example.com/a" << true;
        QTest::newRow("apex") << "https://*.example.com/*" << "https://example.com/" << true;
        QTest::newRow("lookalike") << "https://*.example.com/*" << "https://evilexample.com/" << false;
        QTest::newRow("suffix-trick") << "https://example.com/*" << "https://example.com.evil.org/" << false;
        QTest::newRow("scheme-star") << "*://example.com/*" << "http://example.com/a" << true;
        QTest::newRow("path") << "https://example.com/docs/*" << "https://example.com/other" << false;
        QTest::newRow("query-wild") << "https://example.com/s?q=*" << "https://example.com/s?q=cats" << true;
        QTest::newRow("any-port") << "http://localhost/*" << "http://localhost:3000/app" << true;
        QTest::newRow("explicit-port") << "http://localhost:3000/*" << "http://localhost:4000/" << false;
        QTest::newRow("dot-escaped") << "https://example.com/*" << "https://exampleXcom/" << false;
    }
    void matchPatterns()
    {
        QFETCH(QString, pattern);
        QFETCH(QString, url);
        QFETCH(bool, matches);
        const QString regex = extensions::matchPatternToRegex(pattern);
        QVERIFY(!regex.isEmpty());
        QCOMPARE(QRegularExpression(regex).match(url).hasMatch(), matches);
    }
    void matchPatternsRejectInvalid()
    {
        for (const char *bad : {"file:///*", "ftp://a.example/*", "https://a.*.com/*",
                                "https://*./*", "javascript:alert(1)", "", "example.com"}) {
            QVERIFY2(extensions::matchPatternToRegex(bad).isEmpty(), bad);
        }
    }
    void manifestParsing()
    {
        QString error;
        const auto ok = extensions::parseManifest(
            "{\"name\":\"Dark Mode!\",\"version\":\"1.2\",\"permissions\":[\"tabs\"],"
            "\"content_scripts\":[{\"matches\":[\"https://*.example.com/*\",\"file:///x\"],"
            "\"js\":[\"a.js\",\"../evil.js\"],\"css\":[\"a.css\"],\"run_at\":\"document_start\"}]}",
            &error);
        QVERIFY2(ok.has_value(), qPrintable(error));
        QCOMPARE(ok->id, QString("dark-mode"));
        QCOMPARE(ok->scripts.first().js, QStringList{"a.js"});
        QCOMPARE(ok->scripts.first().runAt, QString("document_start"));
        QCOMPARE(ok->allMatches(), QStringList{"https://*.example.com/*"});
        QVERIFY(ok->warnings.size() >= 3);  // file: pattern, ../ path, permissions

        QVERIFY(!extensions::parseManifest("not json", &error).has_value());
        QVERIFY(!extensions::parseManifest("{\"name\":\"x\",\"background\":{}}", &error).has_value());
        QVERIFY(error.contains("content_scripts"));
        QVERIFY(!extensions::parseManifest("{\"name\":\"__MSG_name__\",\"content_scripts\":[]}", &error).has_value());
    }
    void userScriptParsing()
    {
        QString error;
        const QString source =
            "// ==UserScript==\n// @name  Hello Script\n// @version 2.0\n"
            "// @match https://example.com/*\n// @include /regex/\n// @run-at document-start\n"
            "// @grant GM_setValue\n// ==/UserScript==\nconsole.log(1)";
        const auto result = extensions::parseUserScript(source, "x.user.js", &error);
        QVERIFY2(result.has_value(), qPrintable(error));
        QCOMPARE(result->extension.name, QString("Hello Script"));
        QCOMPARE(result->extension.scripts.first().runAt, QString("document_start"));
        QCOMPARE(result->extension.warnings.size(), 2);  // bad @include + GM_ grant
        QVERIFY(extensions::parseManifest(result->manifestJson, &error).has_value());

        QVERIFY(!extensions::parseUserScript("console.log(1)", "a.js", &error).has_value());
        QVERIFY(!extensions::parseUserScript("// ==UserScript==\n// @name x\n// ==/UserScript==", "a.js", &error).has_value());
    }
    void buildScriptsStaysInsideDirectory()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("ext");
        QFile outside(dir.filePath("secret.js"));
        QVERIFY(outside.open(QIODevice::WriteOnly));
        outside.write("steal()");
        outside.close();
        QFile inside(dir.filePath("ext/a.js"));
        QVERIFY(inside.open(QIODevice::WriteOnly));
        inside.write("document.title='x'");
        inside.close();
#ifndef Q_OS_WIN
        // A symlink pointing out of the extension directory must not be followed.
        // (On Windows QFile::link makes a ".lnk" shortcut file, which QFileInfo
        // resolves differently, so the case is covered on Unix only.)
        QFile::link(dir.filePath("secret.js"), dir.filePath("ext/link.js"));
#endif

        Extension extension;
        extension.id = "t";
        extension.name = "T";
        extension.directory = dir.filePath("ext");
        ContentScript script;
        script.matches = {"https://example.com/*"};
        script.js = {"a.js", "link.js", "missing.js"};
        extension.scripts << script;

        QStringList warnings;
        const QList<InjectableScript> scripts = extensions::buildScripts(extension, &warnings);
        QCOMPARE(scripts.size(), 1);
        QVERIFY(scripts.first().source.contains("document.title='x'"));
        QVERIFY(scripts.first().source.contains("example"));
        QVERIFY(!scripts.first().source.contains("steal()"));
        QCOMPARE(warnings.size(), 2);
    }

    void extensionStoreLifecycle()
    {
        QTemporaryDir work;
        const QString source = work.filePath("src-ext");
        QDir().mkpath(source);
        const auto write = [](const QString &path, const QByteArray &data) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        write(source + "/manifest.json",
              "{\"name\":\"Demo\",\"version\":\"1\",\"content_scripts\":"
              "[{\"matches\":[\"https://example.com/*\"],\"js\":[\"a.js\"]}]}");
        write(source + "/a.js", "document.title='demo'");

        ExtensionStore store(work.filePath("installed"));
        QSignalSpy changed(&store, &ExtensionStore::changed);
        QString error;
        QVERIFY2(store.installFolder(source, &error), qPrintable(error));
        QCOMPARE(store.extensions().size(), qsizetype(1));
        QCOMPARE(store.extensions().first().id, QString("demo"));
        QVERIFY(store.extensions().first().enabled);
        QCOMPARE(store.injectableScripts().size(), qsizetype(1));

        store.setEnabled("demo", false);
        QVERIFY(store.injectableScripts().isEmpty());
        ExtensionStore reloaded(work.filePath("installed"));  // state survives a restart
        QCOMPARE(reloaded.extensions().size(), qsizetype(1));
        QVERIFY(!reloaded.extensions().first().enabled);

        QVERIFY(store.remove("demo"));
        QVERIFY(store.extensions().isEmpty());
        QVERIFY(!QFileInfo::exists(work.filePath("installed/demo")));
        QVERIFY(changed.size() >= 3);

        QVERIFY(!store.installFolder(work.filePath("missing"), &error));
    }
    void extensionStoreUserScript()
    {
        QTemporaryDir work;
        QFile f(work.filePath("hello.user.js"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("// ==UserScript==\n// @name Hello\n// @match https://example.com/*\n// ==/UserScript==\nalert(1)");
        f.close();
        ExtensionStore store(work.filePath("installed"));
        QString error;
        QVERIFY2(store.installUserScript(f.fileName(), &error), qPrintable(error));
        QCOMPARE(store.extensions().first().name, QString("Hello"));
        const QList<InjectableScript> scripts = store.injectableScripts();
        QCOMPARE(scripts.size(), qsizetype(1));
        QVERIFY(scripts.first().source.contains("alert(1)"));
    }
    void extensionStoreArchive()
    {
        const QString zip = QStandardPaths::findExecutable("zip");
        if (zip.isEmpty() || QStandardPaths::findExecutable("unzip").isEmpty()) QSKIP("zip/unzip not available");
        QTemporaryDir work;
        QDir().mkpath(work.filePath("pkg/inner"));
        QFile m(work.filePath("pkg/inner/manifest.json"));
        QVERIFY(m.open(QIODevice::WriteOnly));
        m.write("{\"name\":\"Zipped\",\"content_scripts\":[{\"matches\":[\"https://a.example/*\"],\"js\":[\"a.js\"]}]}");
        m.close();
        QFile j(work.filePath("pkg/inner/a.js"));
        QVERIFY(j.open(QIODevice::WriteOnly));
        j.write("1");
        j.close();
        QProcess p;
        p.setWorkingDirectory(work.filePath("pkg"));
        p.start(zip, {"-qr", work.filePath("ext.zip"), "inner"});
        QVERIFY(p.waitForFinished(10000));

        ExtensionStore store(work.filePath("installed"));
        QString error;
        QVERIFY2(store.installArchive(work.filePath("ext.zip"), &error), qPrintable(error));
        QCOMPARE(store.extensions().first().id, QString("zipped"));
        QVERIFY(!store.installArchive(work.filePath("nope.zip"), &error));
    }

    void textTranslatorTranslatesBatches()
    {
        MockTranslateServer mock;
        QNetworkAccessManager network;
        TextTranslator translator(&network, nullptr, mock.endpoint());
        QSignalSpy done(&translator, &TextTranslator::finished);
        translator.start({"hello", "world", "foo bar"}, "uk");
        QVERIFY(done.wait(8000));
        QCOMPARE(done.first().at(0).toStringList(), QStringList({"HELLO", "WORLD", "FOO BAR"}));
        QCOMPARE(done.first().at(1).toString(), QString("en"));
        QCOMPARE(mock.requests, 1);  // three short texts travel in one request
    }
    void textTranslatorSplitsMergedAnswers()
    {
        MockTranslateServer mock;
        mock.mode = MockTranslateServer::MergeLines;
        QNetworkAccessManager network;
        TextTranslator translator(&network, nullptr, mock.endpoint());
        QSignalSpy done(&translator, &TextTranslator::finished);
        translator.start({"a", "b", "c", "d"}, "uk");
        QVERIFY(done.wait(8000));
        QCOMPARE(done.first().at(0).toStringList(), QStringList({"A", "B", "C", "D"}));
        QVERIFY(mock.requests > 1);  // the batch was halved until the answers matched
    }
    void textTranslatorReportsRateLimit()
    {
        MockTranslateServer mock;
        mock.mode = MockTranslateServer::TooManyRequests;
        QNetworkAccessManager network;
        TextTranslator translator(&network, nullptr, mock.endpoint());
        QSignalSpy failed(&translator, &TextTranslator::failed);
        translator.start({"hello"}, "uk");
        QVERIFY(failed.wait(8000));
        QVERIFY(failed.first().first().toString().contains("429"));
    }
    void textTranslatorEmptyInput()
    {
        QNetworkAccessManager network;
        TextTranslator translator(&network);
        QSignalSpy done(&translator, &TextTranslator::finished);
        translator.start({}, "uk");
        QCOMPARE(done.size(), 1);
    }


    void startPageAppearance()
    {
        StartPageModel plain;
        const QString base = buildStartPageHtml(plain);
        QVERIFY(base.contains("img-src data:"));
        QVERIFY(!base.contains("url(data:"));

        StartPageModel themed;
        themed.explicitScheme = true;
        themed.dark = true;
        themed.accent = "#e5484d";
        themed.backgroundDataUrl = "data:image/jpeg;base64,/9j/4AAQSkZJRgABAQEASABIAAD=";
        const QString html = buildStartPageHtml(themed);
        QVERIFY(html.contains("color-scheme:dark"));
        QVERIFY(html.contains("--accent:#e5484d"));
        QVERIFY(html.contains("url(data:image/jpeg;base64,/9j/4AAQ"));

        // Anything that is not a plain colour / base64 JPEG never reaches the CSS.
        StartPageModel hostile;
        hostile.accent = "red;}body{display:none";
        hostile.backgroundDataUrl = "data:image/jpeg;base64,AAAA);}</style><script>alert(1)</script>";
        const QString safe = buildStartPageHtml(hostile);
        QVERIFY(!safe.contains("display:none"));
        QVERIFY(!safe.contains("<script>alert"));
        QVERIFY(!safe.contains("url(data:"));
    }

    void startPageBackgroundFittingAndFormats()
    {
        QVERIFY(buildStartPageHtml(StartPageModel()).contains("prefers-reduced-motion"));  // animations respect the OS setting
        StartPageModel model;
        model.backgroundDataUrl = "data:image/gif;base64,R0lGODlhAQABAAAAACw=";
        model.backgroundFit = "contain";
        model.backgroundZoom = 150;
        model.backgroundPosX = 20;
        model.backgroundPosY = 80;
        model.backgroundBlur = 6;
        const QString html = buildStartPageHtml(model);
        QVERIFY(html.contains("url(data:image/gif;base64,R0lGOD"));
        QVERIFY(html.contains("20% 80%/contain"));
        QVERIFY(html.contains("transform:scale(1.50)"));
        QVERIFY(html.contains("transform-origin:20% 80%"));
        QVERIFY(html.contains("blur(6px)"));

        // out-of-range and hostile values are bounded or replaced
        StartPageModel hostile;
        hostile.backgroundDataUrl = "data:image/png;base64,iVBORw0KGgo=";
        hostile.backgroundFit = "cover;}body{display:none";
        hostile.backgroundZoom = 9999;
        hostile.backgroundPosX = -50;
        hostile.backgroundBlur = 500;
        const QString safe = buildStartPageHtml(hostile);
        QVERIFY(!safe.contains("display:none"));
        QVERIFY(safe.contains("0% 50%/cover"));
        QVERIFY(safe.contains("transform:scale(3.00)"));
        QVERIFY(safe.contains("blur(20px)"));

        StartPageModel svg;  // only jpeg / png / gif / webp are accepted
        svg.backgroundDataUrl = "data:image/svg+xml;base64,PHN2Zz48L3N2Zz4=";
        QVERIFY(!buildStartPageHtml(svg).contains("url(data:"));
    }

    void backgroundFittingSettingsRoundTripAndClamping()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("settings.ini");
        const Settings defaults;
        QCOMPARE(defaults.backgroundFit, QString("cover"));
        QCOMPARE(defaults.backgroundZoom, 100);

        Settings s;
        s.backgroundFit = "contain";
        s.backgroundZoom = 180;
        s.backgroundPosX = 10;
        s.backgroundPosY = 90;
        s.backgroundBlur = 8;
        QVERIFY(saveSettings(path, s));
        const Settings loaded = loadSettings(path);
        QCOMPARE(loaded.backgroundFit, QString("contain"));
        QCOMPARE(loaded.backgroundZoom, 180);
        QCOMPARE(loaded.backgroundPosX, 10);
        QCOMPARE(loaded.backgroundPosY, 90);
        QCOMPARE(loaded.backgroundBlur, 8);

        QSettings raw(path, QSettings::IniFormat);
        raw.setValue("backgroundFit", "../../etc");
        raw.setValue("backgroundZoom", 5);
        raw.setValue("backgroundPosX", 500);
        raw.setValue("backgroundBlur", -4);
        raw.sync();
        const Settings bad = loadSettings(path);
        QCOMPARE(bad.backgroundFit, defaults.backgroundFit);
        QCOMPARE(bad.backgroundZoom, 100);
        QCOMPARE(bad.backgroundPosX, 100);
        QCOMPARE(bad.backgroundBlur, 0);
    }

    void zoomStepsFollowBrowserPresets()
    {
        QCOMPARE(steppedZoom(1.0, +1), 1.1);
        QCOMPARE(steppedZoom(1.0, -1), 0.9);
        QCOMPARE(steppedZoom(1.1, +1), 1.25);
        QCOMPARE(steppedZoom(1.25, -1), 1.1);
        QCOMPARE(steppedZoom(1.2, +1), 1.25);   // between steps: the nearest one in that direction
        QCOMPARE(steppedZoom(1.2, -1), 1.1);
        QCOMPARE(steppedZoom(5.0, +1), 5.0);    // limits
        QCOMPARE(steppedZoom(0.25, -1), 0.25);
        QCOMPARE(steppedZoom(1.0, 0), 1.0);
        double z = 1.0;
        for (int i = 0; i < 40; ++i) z = steppedZoom(z, +1);
        QCOMPARE(z, 5.0);
        for (int i = 0; i < 40; ++i) z = steppedZoom(z, -1);
        QCOMPARE(z, 0.25);
    }

    void webAppLaunchProfileAndShortcuts()
    {
        const QUrl url("https://mail.example.com/inbox?a=1&b=2");
        QVERIFY(webapp::isInstallable(url));
        QVERIFY(!webapp::isInstallable(QUrl("file:///etc/passwd")));
        QVERIFY(!webapp::isInstallable(QUrl("javascript:alert(1)")));
        QVERIFY(!webapp::isInstallable(QUrl("about:blank")));
        const QString profile = webapp::makeProfileName(url);
        QVERIFY(isValidProfileName(profile));
        QVERIFY(profile.startsWith("app-mail-example-com-"));
        QCOMPARE(webapp::makeProfileName(url), profile);                                  // stable
        QVERIFY(webapp::makeProfileName(QUrl("https://other.example.com/")) != profile);  // per origin
        QVERIFY(webapp::makeProfileName(QUrl("http://mail.example.com/")) != profile);    // scheme matters
        QVERIFY(isValidProfileName(webapp::makeProfileName(QUrl("https://a-very-long-subdomain-name.of-a-site.example.org/"))));
        QVERIFY(isValidProfileName(webapp::makeProfileName(QUrl("https://xn--80ak6aa92e.com/"))));

        // the command line of the shortcut is understood by the launch option parser
        const QStringList arguments = webapp::launchArguments(url);
        const auto options = parseLaunchOptions(arguments);
        QVERIFY(options.isApp());
        QCOMPARE(options.profile, profile);
        QCOMPARE(options.appUrl, url);
        QCOMPARE(options.urls.size(), 1);
        QVERIFY(options.warnings.isEmpty());
        QVERIFY(!parseLaunchOptions({"--app=javascript:alert(1)"}).isApp());
        QVERIFY(!parseLaunchOptions({"--app=file:///etc/passwd"}).isApp());
        QVERIFY(!parseLaunchOptions({"--app=javascript:alert(1)"}).warnings.isEmpty());
        QVERIFY(!parseLaunchOptions({"https://example.com/"}).isApp());

        QVERIFY(webapp::sameSite(QUrl("https://mail.example.com/"), QUrl("https://www.example.com/x")));
        QVERIFY(!webapp::sameSite(QUrl("https://example.com/"), QUrl("https://evil.example.net/")));
        QCOMPARE(webapp::sanitizeFileName("a/b:c*d?\"e<f>g|h"), QString("a b c d e f g h"));
        QCOMPARE(webapp::sanitizeFileName("  ..  "), QString("Застосунок"));
        QCOMPARE(webapp::sanitizeFileName("Пошта"), QString("Пошта"));

        // launchers: arguments are quoted, a name cannot inject another key
        const QString entry = webapp::desktopEntry("My\nExec=evil", "/opt/DMU Browser/DMU", {"--app=https://a.example/?q=a b&c"}, "icon");
        QVERIFY(entry.contains("Name=My Exec=evil\n"));
        QCOMPARE(entry.count("\nExec="), 1);
        QVERIFY(entry.contains("Exec=\"/opt/DMU Browser/DMU\" \"--app=https://a.example/?q=a b&c\"\n"));
        const QString script = webapp::powershellShortcutScript("C:\\Users\\O'Neil\\Desktop\\x.lnk", "C:\\Program Files\\DMU\\DMU.exe",
                                                                {"--profile=app-x-1", "--app=https://a.example/?q=1&r=2"}, "C:\\i.ico", "it's");
        QVERIFY(script.contains("CreateShortcut('C:\\Users\\O''Neil\\Desktop\\x.lnk')"));  // quote doubled
        QVERIFY(script.contains("$s.Arguments='--profile=app-x-1 --app=https://a.example/?q=1&r=2'"));
        QVERIFY(script.contains("$s.Description='it''s'"));
        QVERIFY(script.endsWith("$s.Save()"));
    }

    void readingStatsAndDurations()
    {
        using namespace reading;
        QCOMPARE(statsFromCharacters(0).words, 0);
        const auto small = statsFromCharacters(100);
        QCOMPARE(small.words, 16);
        QCOMPARE(small.readMinutes, 1);        // never "0 min"
        QCOMPARE(small.listenMinutes, 1);
        const auto article = statsFromCharacters(12400);  // ≈ 2000 words
        QCOMPARE(article.words, 2000);
        QCOMPARE(article.readMinutes, 12);                 // 2000 / 180
        QCOMPARE(article.listenMinutes, 15);               // 2000 / 140
        QCOMPARE(statsFromCharacters(12400, 2.0).listenMinutes, 8);   // twice as fast
        QCOMPARE(statsFromCharacters(12400, 99.0).listenMinutes, statsFromCharacters(12400, 3.0).listenMinutes);  // clamped
        QCOMPARE(statsFromCharacters(12400, -1.0).listenMinutes, statsFromCharacters(12400, 0.5).listenMinutes);
        QCOMPARE(formatMinutes(0), QString("0 хв"));
        QCOMPARE(formatMinutes(59), QString("59 хв"));
        QCOMPARE(formatMinutes(60), QString("1 год"));
        QCOMPARE(formatMinutes(65), QString("1 год 5 хв"));
        QCOMPARE(formatMinutes(-5), QString("0 хв"));
    }

    void subtitlesParseSrtVttAndEncodings()
    {
        using namespace subtitles;
        const QByteArray srt = "1\r\n00:00:01,000 --> 00:00:03,500\r\nПривіт, <i>світе</i>!\r\n\r\n"
                               "2\r\n00:01:02,5 --> 00:01:04,000\r\n{\\an8}Рядок 1\r\nРядок 2\r\n\r\n"
                               "3\r\n01:00:00,000 --> 01:00:01,000\r\n<font color=\"red\">червоний</font> & <script>x</script>\r\n";
        const auto cues = parseSubtitles(srt);
        QVERIFY(cues);
        QCOMPARE(cues->size(), 3);
        QCOMPARE(cues->at(0).startMs, qint64(1000));
        QCOMPARE(cues->at(0).endMs, qint64(3500));
        QCOMPARE(cues->at(0).text, QString("Привіт, <i>світе</i>!"));   // allowed markup is kept
        QCOMPARE(cues->at(1).startMs, qint64(62500));                    // "02,5" = 500 ms
        QCOMPARE(cues->at(1).text, QString("Рядок 1\nРядок 2"));         // ASS tag removed
        QCOMPARE(cues->at(2).startMs, qint64(3600000));
        QCOMPARE(cues->at(2).text, QString("червоний &amp; x"));         // markup stripped, text escaped
        QVERIFY(!cues->at(2).text.contains("<script"));

        const QByteArray vtt = "WEBVTT - title\n\nNOTE comment\n\nSTYLE\n::cue{color:red}\n\n"
                               "intro\n00:01.000 --> 00:02.000 align:start position:0%\nPerfect\n\n"
                               "00:00:03.000 --> 00:00:04.000\nSecond --> not an end\n";
        const auto v = parseSubtitles(vtt);
        QVERIFY(v);
        QCOMPARE(v->size(), 2);
        QCOMPARE(v->at(0).startMs, qint64(1000));                        // minutes:seconds only, cue settings ignored
        QCOMPARE(v->at(1).text, QString("Second --&gt; not an end"));     // cannot end the cue early

        // UTF-8 BOM, UTF-16 and Windows-1251
        QVERIFY(parseSubtitles(QByteArray("\xEF\xBB\xBF") + srt));
        // "Привіт" in Windows-1251, written as bytes: the test must not depend on platform codecs
        const QByteArray legacy = QByteArray("1\n00:00:01,000 --> 00:00:02,000\n") + QByteArray("\xCF\xF0\xE8\xE2\xB3\xF2") + "\n";
        QCOMPARE(decodeWindows1251(QByteArray("\xA8\xB8\xAA\xBA\xAF\xBF\xB2\xB3\xA5\xB4\x85\xFF")), QString::fromUtf8("ЁёЄєЇїІіҐґ…я"));
        const auto old = parseSubtitles(legacy);
        QVERIFY(old);
        QCOMPARE(old->at(0).text, QString("Привіт"));
        QByteArray utf16("\xFF\xFE");
        const QString source = QString::fromUtf8("1\n00:00:01,000 --> 00:00:02,000\nOK\n");
        utf16.append(reinterpret_cast<const char *>(source.utf16()), source.size() * 2);
        QVERIFY(parseSubtitles(utf16));

        // garbage and limits
        QVERIFY(!parseSubtitles(""));
        QVERIFY(!parseSubtitles("just some text\nwithout timings"));
        QVERIFY(!parseSubtitles("1\n00:00:05,000 --> 00:00:01,000\nbackwards\n"));    // end before start
        QVERIFY(!parseSubtitles("1\n00:99:99,000 --> 00:99:99,500\nbad time\n"));
        QVERIFY(!parseSubtitles(QByteArray(MaxFileBytes + 1, 'x')));
        QString many;
        for (int i = 0; i < MaxCues + 100; ++i) many += QString("%1\n00:00:01,000 --> 00:00:02,000\nx\n\n").arg(i);
        QCOMPARE(parseSubtitles(many.toUtf8())->size(), MaxCues);
    }

    void subtitlesWebVttOutputAndOffset()
    {
        using namespace subtitles;
        QCOMPARE(formatTimestamp(3723456), QString("01:02:03.456"));
        QCOMPARE(formatTimestamp(-5), QString("00:00:00.000"));
        const QList<Cue> cues{{1000, 3000, "a"}, {5000, 6000, "b"}, {100, 400, "early"}};
        const QString vtt = toWebVtt(cues);
        QVERIFY(vtt.startsWith("WEBVTT\n\n00:00:01.000 --> 00:00:03.000\na\n\n"));
        const QString shifted = toWebVtt(cues, 2000);
        QVERIFY(shifted.contains("00:00:03.000 --> 00:00:05.000\na"));
        const QString earlier = toWebVtt(cues, -500);
        QVERIFY(!earlier.contains("early"));                                  // ended before 0: dropped
        QVERIFY(earlier.contains("00:00:00.500 --> 00:00:02.500\na"));
        QCOMPARE(cleanCueText("a\n\n\nb"), QString("a\nb"));
        QVERIFY(cleanCueText(QString(5000, 'x')).size() <= MaxCueChars);
        // a round trip through WebVTT keeps the cues
        const auto back = parseSubtitles(vtt.toUtf8());
        QVERIFY(back);
        QCOMPARE(back->size(), 3);
        QCOMPARE(back->at(0).text, QString("early"));                          // sorted by start time
    }

    void subtitleSettingsRoundTripAndValidation()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("settings.ini");
        const Settings defaults;
        QVERIFY(defaults.subtitleAuto);
        QCOMPARE(defaults.subtitleLang, QString("uk"));
        Settings s;
        s.subtitleAuto = false;
        s.subtitleLang = "en";
        s.subtitleSize = 150;
        s.subtitleColor = "yellow";
        s.subtitleBackground = 85;
        QVERIFY(saveSettings(path, s));
        const Settings loaded = loadSettings(path);
        QVERIFY(!loaded.subtitleAuto);
        QCOMPARE(loaded.subtitleLang, QString("en"));
        QCOMPARE(loaded.subtitleSize, 150);
        QCOMPARE(loaded.subtitleColor, QString("yellow"));
        QCOMPARE(loaded.subtitleBackground, 85);
        QSettings raw(path, QSettings::IniFormat);
        raw.setValue("subtitleLang", "x\");alert(1)");
        raw.setValue("subtitleColor", "javascript:1");
        raw.setValue("subtitleSize", 5);
        raw.setValue("subtitleBackground", 500);
        raw.sync();
        const Settings bad = loadSettings(path);
        QCOMPARE(bad.subtitleLang, defaults.subtitleLang);
        QCOMPARE(bad.subtitleColor, defaults.subtitleColor);
        QCOMPARE(bad.subtitleSize, 50);
        QCOMPARE(bad.subtitleBackground, 100);
        QVERIFY(video::isValidSubtitleLang("pt-br"));
        QVERIFY(!video::isValidSubtitleLang("english"));
        QVERIFY(!video::isValidSubtitleLang(""));
    }

    void videoLibraryHistoryResumeAndFavorites()
    {
        using namespace video;
        const QUrl page("https://video.example/watch?v=abc&utm_source=x&b=2#t=5");
        QCOMPARE(VideoLibrary::normalizeUrl(page), VideoLibrary::normalizeUrl(QUrl("https://video.example/watch?b=2&v=abc&fbclid=1")));
        QVERIFY(VideoLibrary::normalizeUrl(QUrl("file:///c:/v.mp4")).isEmpty());
        QVERIFY(VideoLibrary::normalizeUrl(QUrl("javascript:1")).isEmpty());
        QVERIFY(!VideoLibrary::normalizeUrl(QUrl("https://u:p@video.example/x")).contains("u:p"));

        VideoLibrary lib;
        QVERIFY(!lib.record(page, "short", 5, 20, 1));                     // clips under a minute are not tracked
        QVERIFY(!lib.record(QUrl("about:blank"), "x", 100, 600, 1));
        QVERIFY(!lib.record(page, "bad", 100, std::numeric_limits<double>::infinity(), 1));
        QVERIFY(!lib.resumePosition(page));
        QVERIFY(lib.record(page, "  My   film ", 8, 3600, 1000));
        QVERIFY(!lib.resumePosition(page));                                  // watched under 15 s: start over
        QVERIFY(lib.record(page, {}, 612, 3600, 2000));
        QCOMPARE(*lib.resumePosition(page), 609.0);                          // a little earlier for context
        QCOMPARE(lib.recent(10).first().title, QString("My film"));          // title kept when a sample has none
        QVERIFY(lib.record(page, {}, 3590, 3600, 3000));                     // last 30 s: finished
        QVERIFY(!lib.resumePosition(page));
        QVERIFY(lib.recent(10).first().finished);
        QVERIFY(lib.record(page, {}, 100, 3600, 4000));                      // watched again: resumes again
        QVERIFY(lib.resumePosition(page));
        const QUrl plain("https://video.example/watch?v=abc");              // another page: other query parameters
        QVERIFY(lib.record(plain, {}, 3400, 3600, 5000));                    // 94 %: not finished
        QVERIFY(lib.resumePosition(plain));
        QVERIFY(lib.record(plain, {}, 3420, 3600, 6000));                    // 95 %: finished
        QVERIFY(!lib.resumePosition(plain));
        QVERIFY(lib.resumePosition(page));                                   // the first page is a separate entry

        // favourites
        QVERIFY(!lib.isFavorite(page));
        QVERIFY(lib.toggleFavorite(page, "My film", 7000));
        QVERIFY(lib.isFavorite(page));
        QCOMPARE(lib.favorites().size(), 1);
        QVERIFY(lib.toggleFavorite(QUrl("https://other.example/v"), "Other", 8000));
        QCOMPARE(lib.favorites().first().title, QString("Other"));          // newest first
        QVERIFY(!lib.toggleFavorite(QUrl("https://other.example/v"), "Other", 9000));
        QCOMPARE(lib.count(), 2);                                            // an unwatched, unfavoured entry disappears (page + plain remain)
        QVERIFY(!lib.toggleFavorite(QUrl("about:blank"), "x", 1));

        // clearing the history keeps favourites but forgets progress
        lib.record(QUrl("https://a.example/1"), "A", 500, 3600, 10000);
        lib.clearHistory();
        QCOMPARE(lib.count(), 1);                                            // only the favourite stays
        QVERIFY(lib.recent(10).isEmpty());
        QVERIFY(lib.isFavorite(page));

        // persistence ignores junk
        VideoLibrary a;
        a.record(page, "T", 200, 3600, 11000);
        a.toggleFavorite(page, "T", 11000);
        VideoLibrary b;
        QVERIFY(b.loadJson(a.toJson()));
        QCOMPARE(b.count(), 1);
        QVERIFY(b.isFavorite(page));
        QCOMPARE(*b.resumePosition(page), 197.0);
        QVERIFY(!b.loadJson("not json"));
        QVERIFY(!b.loadJson("{\"v\":2,\"entries\":[]}"));
        VideoLibrary c;
        QVERIFY(c.loadJson("{\"v\":1,\"entries\":[{\"url\":\"javascript:alert(1)\"},{\"url\":\"https://x.example/#frag\"},"
                           "{\"url\":\"https://ok.example/a\",\"pos\":99999,\"dur\":100,\"title\":\"ok\"},5]}"));
        QCOMPARE(c.count(), 1);                                              // only normalized web addresses survive
        QCOMPARE(c.recent(5).first().position, 100.0);                       // position clamped to the duration

        QCOMPARE(formatPosition(307), QString("5:07"));
        QCOMPARE(formatPosition(3723), QString("1:02:03"));
        QCOMPARE(formatPosition(-4), QString("0:00"));
    }

    void videoLibraryLimitsKeepFavorites()
    {
        using namespace video;
        VideoLibrary lib;
        const QUrl keep("https://keep.example/fav");
        lib.record(keep, "keep", 100, 3600, 1);
        lib.toggleFavorite(keep, "keep", 1);
        for (int i = 0; i < VideoLibrary::MaxEntries + 50; ++i)
            lib.record(QUrl(QString("https://v.example/%1").arg(i)), "v", 100, 3600, 100 + i);
        QCOMPARE(lib.count(), VideoLibrary::MaxEntries);
        QVERIFY(lib.isFavorite(keep));                                       // the oldest entry survives: it is a favourite
        QVERIFY(!lib.resumePosition(QUrl("https://v.example/0")));           // the oldest unfavoured entries were dropped
        QVERIFY(lib.resumePosition(QUrl(QString("https://v.example/%1").arg(VideoLibrary::MaxEntries + 49))));
    }

    void tabArchiveSettingClamps()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("settings.ini");
        QCOMPARE(Settings().tabArchiveDays, 0);                    // off by default: nothing is closed unasked
        Settings s;
        s.tabArchiveDays = 14;
        QVERIFY(saveSettings(path, s));
        QCOMPARE(loadSettings(path).tabArchiveDays, 14);
        QSettings raw(path, QSettings::IniFormat);
        raw.setValue("tabArchiveDays", 99999);
        raw.sync();
        QCOMPARE(loadSettings(path).tabArchiveDays, 365);
        raw.setValue("tabArchiveDays", -3);
        raw.sync();
        QCOMPARE(loadSettings(path).tabArchiveDays, 0);
    }

    void containerStoreValidatesAndPersists()
    {
        using namespace containers;
        QVERIFY(ContainerStore::isValidId("c0123abcd"));
        for (const char *bad : {"", "c1", "c0123abcg", "../c0123abcd", "c0123abcd/", "C0123ABCD", "c0123abcd0", "x0123abcd", "c0123 abc"}) {
            QVERIFY2(!ContainerStore::isValidId(QString::fromLatin1(bad)), bad);
        }
        ContainerStore store;
        QVERIFY(store.add("   ", 0).isEmpty());
        const QString work = store.add("  Робота  ", 3);
        QVERIFY(ContainerStore::isValidId(work));
        QVERIFY(store.add("робота", 1).isEmpty());                         // names are unique, any case
        const QString shop = store.add("Покупки", -3);
        QCOMPARE(store.find(shop)->color, 5);                              // colour wraps into the palette
        QCOMPARE(store.find(work)->name, QString("Робота"));
        QCOMPARE(store.add(QString(100, 'x'), 0).isEmpty(), false);
        QCOMPARE(store.find(store.items().last().id)->name.size(), ContainerStore::MaxNameLength);
        for (int i = store.count(); i < ContainerStore::MaxContainers; ++i) QVERIFY(!store.add(QString("n%1").arg(i), 0).isEmpty());
        QCOMPARE(store.count(), ContainerStore::MaxContainers);
        QVERIFY(store.add("one more", 0).isEmpty());                       // limit
        QVERIFY(store.rename(work, "Офіс"));
        QVERIFY(!store.rename(work, "покупки"));                           // would duplicate another name
        QVERIFY(!store.rename("cdeadbeef", "x"));

        ContainerStore loaded;
        QVERIFY(loaded.loadJson(store.toJson()));
        QCOMPARE(loaded.count(), store.count());
        QCOMPARE(loaded.find(work)->name, QString("Офіс"));
        // removal: gone from the list, its folder is queued for deletion exactly once
        QVERIFY(loaded.remove(work));
        QVERIFY(!loaded.remove(work));
        ContainerStore again;
        QVERIFY(again.loadJson(loaded.toJson()));                          // survives a restart before the folder is deleted
        QCOMPARE(again.takePendingDeletes(), QStringList{work});
        QVERIFY(again.takePendingDeletes().isEmpty());
        // tampered file: ids are used as folder names, so junk is dropped
        ContainerStore evil;
        QVERIFY(evil.loadJson("{\"v\":1,\"items\":[{\"id\":\"../../etc\",\"name\":\"x\"},{\"id\":\"c0123abcd\",\"name\":\"ok\",\"color\":99},"
                              "{\"id\":\"c0123abcd\",\"name\":\"dup\"},{\"id\":\"c1111aaaa\",\"name\":\"\"},5],"
                              "\"pending\":[\"../x\",\"c2222bbbb\"]}"));
        QCOMPARE(evil.count(), 1);
        QCOMPARE(evil.items().first().color, 3);                           // 99 mod 8
        QCOMPARE(evil.takePendingDeletes(), QStringList{"c2222bbbb"});
        QVERIFY(!evil.loadJson("nonsense"));
        QVERIFY(!evil.loadJson("{\"v\":2}"));
    }

    void containerRulesRedirectOnlyWhenSafe()
    {
        using namespace containers;
        using Nav = ContainerStore::Navigation;
        ContainerStore store;
        const QString bank = store.add("Банк", 1), work = store.add("Робота", 2);
        QCOMPARE(ContainerStore::siteForHost("Mail.Bank.UA"), QString("bank.ua"));
        QVERIFY(ContainerStore::siteForHost("192.168.0.1").isEmpty());
        QVERIFY(ContainerStore::siteForHost("localhost").isEmpty());
        QVERIFY(!store.setRule("192.168.0.1", bank));                       // no site, no rule
        QVERIFY(!store.setRule("bank.ua", "cdeadbeef"));                    // unknown container
        QVERIFY(store.setRule("www.bank.ua", bank));                        // stored for the whole site
        QCOMPARE(store.ruleFor("api.bank.ua"), bank);
        QVERIFY(store.ruleFor("example.com").isEmpty());
        // only a typed address or a clicked link moves to the container, and only from another one
        QCOMPARE(store.redirectTarget("bank.ua", QString(), false, Nav::Typed), bank);
        QCOMPARE(store.redirectTarget("bank.ua", work, false, Nav::LinkClicked), bank);
        QVERIFY(store.redirectTarget("bank.ua", bank, false, Nav::Typed).isEmpty());        // already there: no loop
        QVERIFY(store.redirectTarget("bank.ua", QString(), true, Nav::LinkClicked).isEmpty());  // pop-ups keep their opener
        QVERIFY(store.redirectTarget("bank.ua", QString(), false, Nav::Other).isEmpty());   // reload, back, forward
        QVERIFY(store.redirectTarget("example.com", QString(), false, Nav::Typed).isEmpty());
        // a rule may be changed or removed; removing a container removes its rules
        QVERIFY(store.setRule("bank.ua", work));
        QCOMPARE(store.ruleFor("bank.ua"), work);
        QVERIFY(store.setRule("shop.example.com", bank));
        QVERIFY(store.removeRule("sub.shop.example.com"));
        QVERIFY(!store.removeRule("shop.example.com"));
        QVERIFY(store.remove(work));
        QVERIFY(store.ruleFor("bank.ua").isEmpty());
        QVERIFY(store.redirectTarget("bank.ua", QString(), false, Nav::Typed).isEmpty());
        // persistence and a tampered file
        QVERIFY(store.setRule("bank.ua", bank));
        ContainerStore loaded;
        QVERIFY(loaded.loadJson(store.toJson()));
        QCOMPARE(loaded.ruleFor("bank.ua"), bank);
        ContainerStore evil;
        QVERIFY(evil.loadJson("{\"v\":1,\"items\":[{\"id\":\"c0123abcd\",\"name\":\"a\"}],\"rules\":{\"ok.example\":\"c0123abcd\","
                              "\"www.sub.example\":\"c0123abcd\",\"x.example\":\"cffffffff\",\"1.2.3.4\":\"c0123abcd\",\"nodots\":\"c0123abcd\"}}"));
        QCOMPARE(evil.ruleCount(), 1);                                      // only a real site of an existing container
        for (int i = 0; i < ContainerStore::MaxRules + 20; ++i) store.setRule(QString("site%1.example").arg(i), bank);
        QCOMPARE(store.ruleCount(), ContainerStore::MaxRules);
    }

    void downloadSettingsDefaultsRoundTripAndClamping()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("settings.ini");
        const Settings defaults;
        QVERIFY(defaults.advancedDownloads);
        QCOMPARE(defaults.downloadParts, 4);
        QCOMPARE(defaults.downloadConcurrent, 3);
        QCOMPARE(defaults.downloadLimitKbps, 0);
        QVERIFY(defaults.downloadAutoSort);

        Settings s;
        s.advancedDownloads = false;
        s.downloadParts = 6;
        s.downloadConcurrent = 2;
        s.downloadLimitKbps = 2048;
        s.downloadAutoSort = false;
        QVERIFY(saveSettings(path, s));
        const Settings loaded = loadSettings(path);
        QVERIFY(!loaded.advancedDownloads);
        QCOMPARE(loaded.downloadParts, 6);
        QCOMPARE(loaded.downloadConcurrent, 2);
        QCOMPARE(loaded.downloadLimitKbps, 2048);
        QVERIFY(!loaded.downloadAutoSort);

        // Пошкоджений або ворожий файл налаштувань не виходить за межі діапазонів.
        QSettings raw(path, QSettings::IniFormat);
        raw.setValue("downloadParts", 9999);
        raw.setValue("downloadConcurrent", -5);
        raw.setValue("downloadLimitKbps", 999999999);
        raw.sync();
        const Settings bad = loadSettings(path);
        QCOMPARE(bad.downloadParts, 8);
        QCOMPARE(bad.downloadConcurrent, 1);
        QCOMPARE(bad.downloadLimitKbps, 100000);
    }

    void aiSettingsDefaultsRoundTripAndValidation()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("settings.ini");
        const Settings defaults;
        QCOMPARE(defaults.aiModel, QString("claude-haiku-5-5"));
        QVERIFY(!defaults.aiConsent);

        Settings s;
        s.aiModel = "claude-sonnet-5-5";
        s.aiConsent = true;
        QVERIFY(saveSettings(path, s));
        const Settings loaded = loadSettings(path);
        QCOMPARE(loaded.aiModel, QString("claude-sonnet-5-5"));
        QVERIFY(loaded.aiConsent);

        QSettings raw(path, QSettings::IniFormat);
        raw.setValue("aiModel", "bad model\"; drop");
        raw.sync();
        QCOMPARE(loadSettings(path).aiModel, QString("claude-haiku-5-5"));
    }

    void speechSettingsDefaultsRoundTripAndClamping()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("settings.ini");
        const Settings defaults;
        QCOMPARE(defaults.speechRate, 100);
        QCOMPARE(defaults.speechPitch, 100);
        QVERIFY(defaults.speechVoice.isEmpty());

        Settings s;
        s.speechRate = 175;
        s.speechPitch = 120;
        s.speechVoice = "Microsoft Irina";
        QVERIFY(saveSettings(path, s));
        const Settings loaded = loadSettings(path);
        QCOMPARE(loaded.speechRate, 175);
        QCOMPARE(loaded.speechPitch, 120);
        QCOMPARE(loaded.speechVoice, QString("Microsoft Irina"));

        QSettings raw(path, QSettings::IniFormat);
        raw.setValue("speechRate", 9999);
        raw.setValue("speechPitch", -3);
        raw.setValue("speechVoice", QString(5000, 'v'));
        raw.sync();
        const Settings bad = loadSettings(path);
        QCOMPARE(bad.speechRate, 300);
        QCOMPARE(bad.speechPitch, 50);
        QCOMPARE(bad.speechVoice.size(), 200);
    }

    void videoSettingsDefaultsRoundTripAndClamping()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("settings.ini");
        const Settings defaults;
        QCOMPARE(defaults.videoRate, 100);
        QVERIFY(!defaults.videoAutoFullscreen);
        QVERIFY(defaults.videoGestures);

        Settings s;
        s.videoRate = 175;
        s.videoAutoFullscreen = true;
        s.videoGestures = false;
        QVERIFY(saveSettings(path, s));
        const Settings loaded = loadSettings(path);
        QCOMPARE(loaded.videoRate, 175);
        QVERIFY(loaded.videoAutoFullscreen);
        QVERIFY(!loaded.videoGestures);

        QSettings raw(path, QSettings::IniFormat);
        raw.setValue("videoRate", 9999);
        raw.sync();
        QCOMPARE(loadSettings(path).videoRate, 300);
        raw.setValue("videoRate", 1);
        raw.sync();
        QCOMPARE(loadSettings(path).videoRate, 50);
    }

    void appearanceSettingsRoundTripAndValidation()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("settings.ini");
        Settings s;
        s.themeMode = "dark";
        s.accentColor = "#e5484d";
        QVERIFY(saveSettings(path, s));
        const Settings loaded = loadSettings(path);
        QCOMPARE(loaded.themeMode, QString("dark"));
        QCOMPARE(loaded.accentColor, QString("#e5484d"));

        QSettings raw(path, QSettings::IniFormat);
        raw.setValue("themeMode", "rainbow");
        raw.setValue("accentColor", "red;}body{display:none");
        raw.setValue("startBackground", "custom");
        raw.setValue("backgroundImage", "/definitely/missing.jpg");
        raw.setValue("accentFromImage", true);
        raw.sync();
        const Settings bad = loadSettings(path);
        QCOMPARE(bad.themeMode, QString("system"));
        QCOMPARE(bad.accentColor, Settings().accentColor);
        QVERIFY(bad.backgroundImage.isEmpty());
        QVERIFY(!bad.accentFromImage);
    }

    void startBackgroundSettingsAndCompatibility()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("settings.ini");
        Settings s;
        s.startBackground = "aurora";
        s.backgroundDim = 40;
        QVERIFY(saveSettings(path, s));
        const Settings loaded = loadSettings(path);
        QCOMPARE(loaded.startBackground, QString("aurora"));
        QCOMPARE(loaded.backgroundDim, 40);

        QSettings raw(path, QSettings::IniFormat);
        raw.setValue("startBackground", "../../etc/passwd");
        raw.setValue("backgroundDim", 500);
        raw.sync();
        const Settings bad = loadSettings(path);
        QCOMPARE(bad.startBackground, Settings().startBackground);  // unknown id => default
        QCOMPARE(bad.backgroundDim, 80);                            // clamped

        raw.setValue("startBackground", "custom");                  // custom without an image
        raw.sync();
        QCOMPARE(loadSettings(path).startBackground, QString("none"));

        // A settings file from before built-in backgrounds: a stored image means "custom".
        const QString image = dir.filePath("bg.jpg");
        QVERIFY(QImage(8, 8, QImage::Format_RGB32).save(image, "JPEG"));
        QSettings legacy(dir.filePath("legacy.ini"), QSettings::IniFormat);
        legacy.setValue("backgroundImage", image);
        legacy.sync();
        QCOMPARE(loadSettings(dir.filePath("legacy.ini")).startBackground, QString("custom"));
        QVERIFY(isValidStartBackground("none") && isValidStartBackground("dawn") && isValidStartBackground("anim_stars"));
        QVERIFY(!isValidStartBackground("x"));
    }

    void startPageLightBackgroundAndDim()
    {
        StartPageModel dark;
        dark.backgroundDataUrl = "data:image/jpeg;base64,/9j/4AAQ";
        dark.backgroundDim = 40;
        const QString darkHtml = buildStartPageHtml(dark);
        QVERIFY(darkHtml.contains("rgba(0,0,0,0.40)"));
        QVERIFY(darkHtml.contains("h1,footer{color:#fff"));

        StartPageModel light = dark;
        light.backgroundLight = true;
        const QString lightHtml = buildStartPageHtml(light);
        QVERIFY(lightHtml.contains("rgba(255,255,255,0.20)"));
        QVERIFY(lightHtml.contains("h1,footer{color:#14161a"));

        StartPageModel clamped = dark;
        clamped.backgroundDim = 999;
        QVERIFY(buildStartPageHtml(clamped).contains("rgba(0,0,0,0.80)"));
    }

    void startPageAnimatedBackgrounds()
    {
        for (const QString id : {"anim_aurora", "anim_stars", "anim_grid", "anim_waves"}) {
            StartPageModel model;
            model.animation = id;
            model.backgroundDim = 30;
            const QString html = buildStartPageHtml(model);
            QVERIFY2(html.contains("class=\"bg " + id.mid(5) + "\""), qPrintable(id));
            QVERIFY2(html.contains("@keyframes"), qPrintable(id));
            QVERIFY(html.contains("prefers-reduced-motion"));
            QVERIFY(html.contains("rgba(0,0,0,0.30)"));
            QVERIFY(!html.contains("<script"));
            QVERIFY(html.contains("style-src 'unsafe-inline'; img-src data:"));  // CSP unchanged
            QVERIFY(!html.contains("%9") && !html.contains("%8"));              // all placeholders filled
        }
        // The data URL inside the wave CSS must survive substitution intact.
        StartPageModel waves;
        waves.animation = "anim_waves";
        QVERIFY(buildStartPageHtml(waves).contains("data:image/svg+xml,%3Csvg xmlns="));
        // Unknown ids and hostile values never reach the page.
        StartPageModel hostile;
        hostile.animation = "anim_x;}body{display:none";
        const QString safe = buildStartPageHtml(hostile);
        QVERIFY(!safe.contains("display:none") && !safe.contains("class=\"bg"));
        // A bookmark titled "%6" must not be replaced by the version string.
        StartPageModel tricky;
        tricky.shortcuts.append({"%6 %8", QUrl("https://example.com")});
        QVERIFY(buildStartPageHtml(tricky).contains("<b>%6 %8</b>"));
    }

    // ---- reader mode
    void readerRendersOnlyWhitelistedMarkup()
    {
        QString error;
        const QString json = QString::fromUtf8(
            "{\"title\":\"<b>Title</b> & co\",\"byline\":\"A. Author\",\"site\":\"example.com\",\"lang\":\"en\",\"chars\":900,\"blocks\":["
            "{\"t\":\"h\",\"l\":2,\"x\":\"Intro <script>alert(1)</script>\"},"
            "{\"t\":\"p\",\"r\":[{\"x\":\"Hello \"},{\"x\":\"link\",\"h\":\"https://example.com/a?b=1&c=2\"},{\"x\":\" bad\",\"h\":\"javascript:alert(1)\"}]},"
            "{\"t\":\"img\",\"s\":\"https://img.example.com/a.jpg\",\"a\":\"alt \\\" onerror=\\\"x\"},"
            "{\"t\":\"img\",\"s\":\"javascript:alert(2)\",\"a\":\"evil\"},"
            "{\"t\":\"img\",\"s\":\"data:text/html,<script>1</script>\",\"a\":\"evil2\"},"
            "{\"t\":\"ul\",\"i\":[[{\"x\":\"one\"}],[{\"x\":\"two\"}]]},"
            "{\"t\":\"pre\",\"x\":\"if (a < b) {}\"},"
            "{\"t\":\"script\",\"x\":\"alert(3)\"},"
            "{\"t\":\"q\",\"r\":[{\"x\":\"quote\"}]}]}");
        const auto article = reader::parseArticle(json, &error);
        QVERIFY2(article.has_value(), qPrintable(error));
        const QString html = reader::renderHtml(*article, QUrl("https://example.com/post"), false, "#e5484d");

        QVERIFY(html.contains("&lt;b&gt;Title&lt;/b&gt; &amp; co"));            // title escaped
        QVERIFY(html.contains("Intro &lt;script&gt;alert(1)&lt;/script&gt;"));  // text stays text
        QVERIFY(html.contains("href=\"https://example.com/a?b=1&amp;c=2\""));
        QVERIFY(!html.contains("javascript:"));
        QVERIFY(!html.contains("data:text/html"));
        QVERIFY(!html.contains("alert(2)") && !html.contains("alert(3)"));
        QVERIFY(html.contains("<li>one</li>"));
        QVERIFY(html.contains("<pre>if (a &lt; b) {}</pre>"));
        QVERIFY(html.contains("<blockquote>quote</blockquote>"));
        QVERIFY(html.contains("alt=\"alt &quot; onerror=&quot;x\""));            // attribute cannot be broken out of
        QVERIFY(html.contains("--accent:#e5484d"));
        QCOMPARE(html.count("<script>"), 1);                                    // only the reader's own script
        QVERIFY(html.contains("max-width:100%;"));                              // '%' survived QString::arg
        QVERIFY(!html.contains("%%"));
        QVERIFY(html.contains("i=i+1;if(i>2)i=0"));

        const QString dark = reader::renderHtml(*article, QUrl(), true, "not a color");
        QVERIFY(dark.contains("--bg:#16181c"));
        QVERIFY(dark.contains("--accent:#2f6df6"));                              // invalid accent replaced
    }
    void readerRejectsNonArticles()
    {
        QString error;
        QVERIFY(!reader::parseArticle("not json", &error).has_value());
        QVERIFY(!reader::parseArticle("{\"title\":\"x\",\"chars\":40,\"blocks\":[{\"t\":\"p\",\"r\":[{\"x\":\"short\"}]}]}", &error).has_value());
        QVERIFY(error.contains("не схожа"));
        QVERIFY(reader::extractScript().contains("JSON.stringify"));
        QVERIFY(!reader::extractScript().contains("%1"));
    }

    void permissionStoreRemembersAndPersists()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("permissions.json");
        const QUrl site("https://Example.com:443/page?x=1#y");
        {
            PermissionStore store(path);
            QCOMPARE(store.decision(site, "camera"), PermissionDecision::Ask);
            QVERIFY(store.set(site, "camera", PermissionDecision::Allow));
            QVERIFY(store.set(site, "geolocation", PermissionDecision::Deny));
            QCOMPARE(store.decision(QUrl("https://example.com:443/other"), "camera"), PermissionDecision::Allow);
            QCOMPARE(store.decision(QUrl("https://other.org/"), "camera"), PermissionDecision::Ask);   // per site
            QCOMPARE(store.decision(QUrl("http://example.com:443/"), "camera"), PermissionDecision::Ask);  // per scheme

            // never remember "allow" for screen sharing, clipboard, mouse lock
            QVERIFY(!store.set(site, "screen", PermissionDecision::Allow));
            QVERIFY(!store.set(site, "clipboard", PermissionDecision::Allow));
            QVERIFY(store.set(site, "screen", PermissionDecision::Deny));  // deny is fine
            QVERIFY(!store.set(site, "bogus-key", PermissionDecision::Deny));
            QVERIFY(!store.set(QUrl("about:blank"), "camera", PermissionDecision::Allow));
        }
        PermissionStore reloaded(path);  // survives a restart
        QCOMPARE(reloaded.entries().size(), qsizetype(3));
        QCOMPARE(reloaded.decision(site, "geolocation"), PermissionDecision::Deny);

        QVERIFY(reloaded.set(site, "camera", PermissionDecision::Ask));  // "ask again" removes the entry
        QCOMPARE(reloaded.entries().size(), qsizetype(2));
        QVERIFY(!reloaded.remove("https://example.com:443", "camera"));
        reloaded.clear();
        QVERIFY(reloaded.entries().isEmpty());
    }
    void permissionStoreRejectsTamperedFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("permissions.json");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[{\"origin\":\"https://ok.example\",\"key\":\"camera\",\"decision\":\"allow\"},"
                "{\"origin\":\"https://ok.example\",\"key\":\"screen\",\"decision\":\"allow\"},"
                "{\"origin\":\"javascript:alert(1)\",\"key\":\"camera\",\"decision\":\"allow\"},"
                "{\"origin\":\"https://ok.example/path\",\"key\":\"camera\",\"decision\":\"deny\"},"
                "{\"origin\":\"https://bad.example\",\"key\":\"nope\",\"decision\":\"allow\"},"
                "{\"origin\":\"https://x.example\",\"key\":\"camera\",\"decision\":\"maybe\"}]");
        f.close();
        PermissionStore store(path);
        QCOMPARE(store.entries().size(), qsizetype(1));  // only the first line is valid
        QCOMPARE(store.entries().first().key, QString("camera"));

        PermissionStore memoryOnly{QString()};  // private windows: nothing written
        QVERIFY(memoryOnly.set(QUrl("https://a.example"), "camera", PermissionDecision::Deny));
        QCOMPARE(memoryOnly.entries().size(), qsizetype(1));
    }

};

QTEST_MAIN(DmuTests)
#include "test_main.moc"
