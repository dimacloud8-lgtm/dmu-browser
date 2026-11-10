#include "core/app_info.h"
#include "core/file_utils.h"
#include "core/instance_channel.h"
#include "core/launch_options.h"
#include "core/policy.h"
#include "core/settings.h"
#include "core/url_utils.h"
#include "data/url_record_store.h"
#include "data/zoom_store.h"
#include "net/filter_interceptor.h"
#include "net/tor_manager.h"
#include "ui/start_page.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <atomic>
#include <thread>

using namespace dmu;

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
        QTest::newRow("word->search") << "hello" << "https://duckduckgo.com/?q=hello";
        QTest::newRow("spaces->search") << "a b" << "https://duckduckgo.com/?q=a%20b";
        QTest::newRow("javascript") << "javascript:alert(1)"
                                    << "https://duckduckgo.com/?q=javascript%3Aalert%281%29";
        QTest::newRow("file") << "file:///etc/passwd"
                              << "https://duckduckgo.com/?q=file%3A%2F%2F%2Fetc%2Fpasswd";
        QTest::newRow("data") << "data:text/html,x"
                              << "https://duckduckgo.com/?q=data%3Atext%2Fhtml%2Cx";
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

};

QTEST_MAIN(DmuTests)
#include "test_main.moc"
