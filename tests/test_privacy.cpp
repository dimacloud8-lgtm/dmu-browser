#include "data/permission_store.h"
#include "privacy/cosmetic_filters.h"
#include "privacy/forget_sites.h"
#include "privacy/list_subscriptions.h"
#include "privacy/password_audit.h"
#include "privacy/permission_ledger.h"
#include "privacy/privacy_score.h"
#include "privacy/privacy_stats.h"
#include "privacy/qr_content.h"
#include "privacy/safe_browsing.h"
#include "privacy/site_utils.h"
#include "privacy/stats_store.h"
#include "privacy/vault_crypto.h"

#include <QtTest>

using namespace dmu::privacy;

class PrivacyTest : public QObject
{
    Q_OBJECT

private slots:
    void siteOf_data()
    {
        QTest::addColumn<QString>("host");
        QTest::addColumn<QString>("site");
        QTest::newRow("sub") << "a.b.example.com" << "example.com";
        QTest::newRow("couk") << "www.bbc.co.uk" << "bbc.co.uk";
        QTest::newRow("comua") << "news.example.com.ua" << "example.com.ua";
        QTest::newRow("ip") << "192.168.1.5" << "192.168.1.5";
        QTest::newRow("single") << "localhost" << "localhost";
    }
    void siteOf()
    {
        QFETCH(QString, host);
        QFETCH(QString, site);
        QCOMPARE(dmu::privacy::siteOf(host), site);
    }
    void thirdParty()
    {
        QVERIFY(isThirdParty("www.a.com", "cdn.b.com"));
        QVERIFY(!isThirdParty("www.a.com", "static.a.com"));
    }

    void statsCountAndMonths()
    {
        PrivacyStats s;
        s.recordBlocked("2026-11-18", "a.com", BlockKind::Ad);
        s.recordBlocked("2026-11-18", "a.com", BlockKind::Tracker);
        s.recordBlocked("2026-11-19", "b.com", BlockKind::Policy);
        s.recordCookie("2026-11-19", "b.com", "t.example.net");
        s.recordPage("2026-11-19", "b.com", false);
        s.recordFingerprint("2026-11-19", "b.com");
        QCOMPARE(s.totals("2026-11-18").blocked(), 2);
        const Counts month = s.totalsFor("2026-11");
        QCOMPARE(month.blocked(), 3);
        QCOMPARE(month.cookies, 1);
        QCOMPARE(month.insecurePages, 1);
        QCOMPARE(month.fingerprint, 1);
        QCOMPARE(s.totalsFor("2026-10").blocked(), 0);
        const auto top = s.topSites("2026-11", 5);
        QCOMPARE(top.size(), 2);
        QCOMPARE(top.first().site, QString("a.com")); // 2 vs (1 + 1 cookie): tie broken by name
        QCOMPARE(s.lastDays("2026-11-19", 3).size(), 3);
        QCOMPARE(s.lastDays("2026-11-19", 3).first().first, QString("2026-11-17"));
        const auto summary = s.siteSummary("b.com", "2026-11-01");
        QVERIFY(summary.has_value());
        QVERIFY(summary->thirdParties.contains("example.net"));
        QVERIFY(!s.siteSummary("zzz.com", "2026-01-01").has_value());
    }
    void statsJsonRoundTripAndPrune()
    {
        PrivacyStats s;
        s.recordBlocked("2025-01-01", "old.com", BlockKind::Ad);
        s.recordBlocked("2026-11-19", "a.com", BlockKind::Tracker);
        const PrivacyStats back = PrivacyStats::fromJson(s.toJson());
        QCOMPARE(back.totals("2026-11-19").trackers, 1);
        PrivacyStats p = back;
        p.prune("2026-11-19");
        QCOMPARE(p.totals("2025-01-01").blocked(), 0);   // beyond 400 days
        QCOMPARE(p.totals("2026-11-19").trackers, 1);
        PrivacyStats detail;
        detail.recordBlocked("2026-08-01", "x.com", BlockKind::Ad);
        detail.prune("2026-11-19");                       // > 62 days: totals kept, detail dropped
        QCOMPARE(detail.totals("2026-08-01").ads, 1);
        QVERIFY(!detail.siteSummary("x.com", "2026-01-01").has_value());
        QCOMPARE(PrivacyStats::fromJson(QJsonDocument::fromJson("{\"days\":{\"bad\":{},\"2026-01-01\":5}}")).totalsFor("").blocked(), 0);
    }
    void statsBounds()
    {
        PrivacyStats s;
        for (int i = 0; i < 100; ++i) s.recordBlocked("2026-11-19", QString("s%1.com").arg(i), BlockKind::Ad);
        QCOMPARE(s.totals("2026-11-19").ads, 100);
        QCOMPARE(s.topSites("2026-11-19", 1000).size(), PrivacyStats::MaxSitesPerDay);
    }
    void storeIsThreadSafeAndDedups()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("stats.json");
        {
            PrivacyStatsStore store(path);
            store.setFixedDay("2026-11-19");
            QVector<QThread *> threads;
            for (int t = 0; t < 4; ++t) {
                threads << QThread::create([&store] {
                    for (int i = 0; i < 500; ++i) {
                        store.recordBlocked("a.com", BlockKind::Tracker);
                        store.noteThirdParty("a.com", "cdn.x.net");
                        store.noteCookie("a.com", "cdn.x.net");
                    }
                });
                threads.last()->start();
            }
            for (QThread *th : threads) { th->wait(); delete th; }
            store.recordPage("a.com", true);
            const auto counts = store.read([](const PrivacyStats &s, const QString &day) { return s.totals(day); });
            QCOMPARE(counts.trackers, 2000);
            QCOMPARE(counts.cookies, 1);   // once per site/day/host
            QCOMPARE(counts.pages, 1);
        }
        PrivacyStatsStore reloaded(path);                 // destructor flushed to disk
        reloaded.setFixedDay("2026-11-19");
        QCOMPARE(reloaded.read([](const PrivacyStats &s, const QString &d) { return s.totals(d).trackers; }), 2000);
        reloaded.clear();
        QCOMPARE(reloaded.read([](const PrivacyStats &s, const QString &d) { return s.totals(d).trackers; }), 0);
    }
    void permissionStoreTemporaryAndIdle()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("permissions.json");
        const QUrl site("https://a.example/page");
        {
            dmu::PermissionStore store(path);
            QVERIFY(store.set(site, "geolocation", dmu::PermissionDecision::Allow));
            QVERIFY(store.set(QUrl("https://b.example"), "camera", dmu::PermissionDecision::Deny));
            QVERIFY(store.allowTemporarily(QUrl("https://c.example"), "microphone", 1));
            QVERIFY(!store.allowTemporarily(QUrl("https://c.example"), "screen", 1000)); // never remembered as allow
            QVERIFY(store.usage("https://a.example", "geolocation").has_value());
            QTest::qWait(5);
            const auto revoked = store.sweep(30);
            QCOMPARE(revoked.size(), 1);
            QCOMPARE(revoked.first().second, QString("microphone"));
            QCOMPARE(store.decision(QUrl("https://c.example"), "microphone"), dmu::PermissionDecision::Ask);
            QCOMPARE(store.decision(site, "geolocation"), dmu::PermissionDecision::Allow);
            QCOMPARE(store.sweep(30).size(), 0);
        }
        dmu::PermissionStore reloaded(path);                // rules and usage survive a restart
        QCOMPARE(reloaded.decision(site, "geolocation"), dmu::PermissionDecision::Allow);
        const auto usage = reloaded.usage("https://a.example", "geolocation");
        QVERIFY(usage.has_value());
        reloaded.touch(site, "geolocation");
        QVERIFY(reloaded.usage("https://a.example", "geolocation")->lastUsedAt >= usage->lastUsedAt);
        reloaded.remove("https://a.example", "geolocation");
        QVERIFY(!reloaded.usage("https://a.example", "geolocation").has_value());
    }
    void classify()
    {
        QCOMPARE(classifyHost("ad.doubleclick.net"), BlockKind::Ad);
        QCOMPARE(classifyHost("www.google-analytics.com"), BlockKind::Tracker);
    }

    void scoring()
    {
        QCOMPARE(computeScore({}).value, 100);
        QCOMPARE(computeScore({}).grade, Grade::A);
        SiteSignals bad;
        bad.secure = false;
        bad.thirdPartyHosts = 20;
        bad.trackersBlocked = 40;
        bad.thirdPartyCookies = 9;
        bad.fingerprintAttempts = 5;
        bad.sensitivePermissions = 3;
        const PrivacyScore s = computeScore(bad);
        QCOMPARE(s.value, 0);
        QCOMPARE(s.grade, Grade::F);
        QCOMPARE(s.reasons.size(), 6);
        SiteSignals mild;
        mild.thirdPartyHosts = 3;
        QCOMPARE(computeScore(mild).value, 94);
    }

    void ledger()
    {
        PermissionLedger l;
        const qint64 day = PermissionLedger::DayMs;
        l.onGranted("https://a.com", "camera", 0);
        l.onGranted("https://b.com", "geolocation", 0, 1000);
        PermissionLedger::AllowedMap allowed{{"https://a.com", {"camera"}}, {"https://b.com", {"geolocation"}}};
        QCOMPARE(l.due(500, 30, allowed).size(), 0);
        QCOMPARE(l.due(1000, 30, allowed).size(), 1);                  // temporary grant expired
        QCOMPARE(l.due(31 * day, 30, allowed).size(), 2);              // idle
        l.touch("https://a.com", "camera", 30 * day);
        QCOMPARE(l.due(31 * day, 30, allowed).size(), 1);
        QCOMPARE(l.due(31 * day, 0, allowed).size(), 1);               // idle check off, expiry still applies
        l.seedMissing({{"https://c.com", {"microphone"}}}, 5);
        QVERIFY(l.entry("https://c.com", "microphone").has_value());
        const PermissionLedger back = PermissionLedger::fromJson(l.toJson());
        QCOMPARE(back.entry("https://b.com", "geolocation")->expiresAt, qint64(1000));
        l.forget("https://a.com", "camera");
        QVERIFY(!l.entry("https://a.com", "camera").has_value());
    }

    void audit()
    {
        const qint64 now = 2'000'000'000'000;
        const QList<AuditEntry> entries{
            {1, "a.com", "u", "Sh4red!Pass#1", now},
            {2, "b.com", "u", "Sh4red!Pass#1", now},
            {3, "c.com", "u", "123456", now},
            {4, "d.com", "u", "", now},
            {5, "e.com", "u", "Zq9!vLm2#xRt8", 1'000'000'000'000},
        };
        const AuditReport r = auditPasswords(entries, now);
        QCOMPARE(r.reused.size(), 1);
        QCOMPARE(r.reused.first().size(), 2);
        QCOMPARE(r.weak.size(), 1);
        QCOMPARE(r.empty.size(), 1);
        QCOMPARE(r.old.size(), 1);
        QCOMPARE(r.issueCount(), 5);
        QCOMPARE(passwordStrength("password"), Strength::VeryWeak);
        QVERIFY(passwordStrength("Zq9!vLm2#xRt8Kp4wY") >= Strength::Strong);
        QCOMPARE(passwordStrength("aaaaaaaa"), Strength::VeryWeak);
    }

    void qr()
    {
        QCOMPARE(QrContent::classify(" https://Example.com/a ").kind, QrContent::Kind::Link);
        QCOMPARE(QrContent::classify("https://Example.com/a").host, QString("example.com"));
        QVERIFY(QrContent::classify("http://example.com").insecure);
        QCOMPARE(QrContent::classify("javascript:alert(1)").kind, QrContent::Kind::Unsafe);
        QCOMPARE(QrContent::classify("DATA:text/html,x").kind, QrContent::Kind::Unsafe);
        QCOMPARE(QrContent::classify("hello world").kind, QrContent::Kind::Text);
        QCOMPARE(QrContent::classify("https://a.com/ b").kind, QrContent::Kind::Text);
        QCOMPARE(QrContent::classify("mailto:a@b.c").kind, QrContent::Kind::Text);
    }

    // Vector produced by the Python reference implementation (shared with the Kotlin tests).
    void cosmeticGenericDomainAndExceptionRules()
    {
        CosmeticFilters f;
        const int accepted = f.addList(QStringLiteral(
            "! comment\n[Adblock Plus 2.0]\n"
            "##.ad-banner\n"
            "example.com##div.promo\n"
            "example.com,~shop.example.com##.sponsored\n"
            "other.org#@#.ad-banner\n"
            "||tracker.net^\n"));
        QCOMPARE(accepted, 4);  // network rules and comments are not cosmetic
        QVERIFY(f.cssFor("news.com").contains(".ad-banner{display:none!important}"));
        QVERIFY(!f.cssFor("news.com").contains("promo"));
        const QString example = f.cssFor("www.example.com");  // subdomains of a listed domain match
        QVERIFY(example.contains("div.promo{display:none!important}"));
        QVERIFY(example.contains(".sponsored{"));
        QVERIFY(example.contains(".ad-banner{"));
        QVERIFY(!f.cssFor("shop.example.com").contains(".sponsored"));  // ~excluded subdomain
        QVERIFY(f.cssFor("shop.example.com").contains("div.promo"));
        QVERIFY(!f.cssFor("notexample.com").contains("promo"));        // not a suffix match on text
        QVERIFY(!f.cssFor("other.org").contains(".ad-banner"));          // exception wins on that site
        QVERIFY(f.cssFor("sub.other.org").isEmpty());
        QVERIFY(f.cssFor("EXAMPLE.COM").contains("div.promo"));          // case-insensitive host
    }

    void cosmeticRejectsUnsafeAndProceduralSelectors()
    {
        const QStringList bad{
            "}body{display:none", "a{color:red}", ".x;background:url(http://evil/)", "div:has-text(Ad)", "div:-abp-contains(x)",
            "//div[@class]", "div:xpath(//a)", "a[href=\"x]", "div:not(.a", ".a)", "@import url(x)", ".a /* c */",
            "x\\3a y", "script+js(aopr, x)", "", "<img src=x onerror=1>"};
        for (const QString &selector : bad) {
            QVERIFY2(!CosmeticFilters::isSafeSelector(selector), qPrintable(selector));
        }
        QVERIFY(CosmeticFilters::isSafeSelector("div[class*=\"ad-\"] > a:not(.keep)"));
        QVERIFY(CosmeticFilters::isSafeSelector("#sidebar .widget:has(> .sponsored)"));
        QVERIFY(!CosmeticFilters::isSafeSelector(QString(CosmeticFilters::MaxSelectorLength + 1, 'a')));
        CosmeticFilters f;
        QCOMPARE(f.addList("##}body{display:none\nexample.com##.ok\n*.bad.com##.x\n/re/.com##.y\n##div:has-text(x)\n"), 1);
        QCOMPARE(f.cssFor("example.com"), QStringLiteral(".ok{display:none!important}"));
    }

    void cosmeticSaveLoadAndLimits()
    {
        QTemporaryDir dir;
        CosmeticFilters f;
        f.addList("##.a\nexample.com,~x.example.com##.b\ny.org#@#.a\n##.a\n");  // duplicate is stored once
        QCOMPARE(f.ruleCount(), 3);
        const QString path = dir.filePath("cosmetic.txt");
        QVERIFY(f.saveToFile(path));
        CosmeticFilters g;
        QVERIFY(g.loadFromFile(path));
        QCOMPARE(g.ruleCount(), 3);
        QCOMPARE(g.cssFor("example.com"), f.cssFor("example.com"));
        QCOMPARE(g.cssFor("y.org"), f.cssFor("y.org"));
        QVERIFY(!g.loadFromFile(dir.filePath("missing.txt")));
        // the page is never flooded: the number of selectors is capped
        QString many;
        for (int i = 0; i < CosmeticFilters::MaxSelectorsPerPage + 500; ++i) many += QStringLiteral("##.c%1\n").arg(i);
        CosmeticFilters big;
        QVERIFY(big.addList(many) > CosmeticFilters::MaxSelectorsPerPage);
        QCOMPARE(big.cssFor("a.com").count("{display:none!important}"), CosmeticFilters::MaxSelectorsPerPage);
    }

    void safeBrowsingKnownHostsAndHeuristics()
    {
        using Level = SafetyVerdict::Level;
        SafeBrowsing sb;
        QCOMPARE(sb.addHostList("# comment\nevil.example\n0.0.0.0 bad.test\n||phish.org^\nnot a host line\nEVIL.example\n"), 3);
        const auto level = [&](const char *url) { return sb.check(QUrl(QString::fromUtf8(url))).level; };
        QCOMPARE(level("https://evil.example/login"), Level::Malicious);
        QCOMPARE(level("http://a.b.evil.example/"), Level::Malicious);  // subdomain of a listed host
        QCOMPARE(level("https://bad.test/"), Level::Malicious);
        QCOMPARE(level("https://phish.org/"), Level::Malicious);
        QCOMPARE(level("https://notevil.example/"), Level::Safe);        // not a suffix match on text
        QCOMPARE(level("https://example.com/"), Level::Safe);
        QCOMPARE(level("https://www.google.com/search?q=x"), Level::Safe);
        QCOMPARE(level("https://accounts.google.com/"), Level::Safe);    // the real service is never flagged
        QCOMPARE(level("https://privatbank.ua/"), Level::Safe);
        QCOMPARE(level("ftp://evil.example/"), Level::Safe);             // only web pages
        QCOMPARE(level("https://paypal.com@evil2.example/"), Level::Suspicious);
        QCOMPARE(level("https://paypal.com.secure-login.example/"), Level::Suspicious);
        QCOMPARE(level("https://privatbank.ua-verify.example/"), Level::Suspicious);
        QCOMPARE(level("https://paypal-support.example/"), Level::Suspicious);
        QCOMPARE(level("http://203.0.113.9/signin/verify"), Level::Suspicious);
        QCOMPARE(level("http://203.0.113.9/images/logo.png"), Level::Safe);  // an IP alone is not suspicious
        QCOMPARE(sb.check(QUrl(QStringLiteral("https://\u043f\u0440\u0438\u043a\u043b\u0430\u0434.ua/"))).level, Level::Safe);  // a genuine Cyrillic domain
        QVERIFY(SafeBrowsing::mixesScripts(QStringLiteral("p\u0430ypal")));  // Cyrillic "а" among Latin letters
        QVERIFY(!SafeBrowsing::mixesScripts(QStringLiteral("paypal")));
        QVERIFY(!SafeBrowsing::mixesScripts(QStringLiteral("\u043f\u0440\u0438\u043a\u043b\u0430\u0434")));
        const QUrl homograph(QStringLiteral("https://p\u0430ypal.com/"));  // Cyrillic а inside "paypal"
        QCOMPARE(sb.check(homograph).level, Level::Suspicious);
        QVERIFY(!sb.check(homograph).reason.isEmpty());
    }

    void safeBrowsingPersistsAndLimitsInput()
    {
        QTemporaryDir dir;
        SafeBrowsing a;
        a.addHostList("one.example\ntwo.example\n");
        const QString path = dir.filePath("malicious.txt");
        QVERIFY(a.saveToFile(path));
        SafeBrowsing b;
        QVERIFY(b.loadFromFile(path));
        QCOMPARE(b.hostCount(), 2);
        QVERIFY(b.check(QUrl("https://two.example/")).level == SafetyVerdict::Level::Malicious);
        QVERIFY(!b.loadFromFile(dir.filePath("none.txt")));
        QCOMPARE(b.addHostList("bad host\n..\n-x.example\nlocalhost\nok-1.example\n"), 1);  // invalid names are dropped
    }

    void forgetSitesToggleValidateAndPersist()
    {
        ForgetSites f;
        QCOMPARE(ForgetSites::siteOfUrl(QUrl("https://www.news.example.com/a")), QString("example.com"));
        QCOMPARE(ForgetSites::siteOfUrl(QUrl("https://bbc.co.uk/")), QString("bbc.co.uk"));
        QVERIFY(ForgetSites::siteOfUrl(QUrl("http://192.168.0.1/")).isEmpty());   // bare IP: no site
        QVERIFY(ForgetSites::siteOfUrl(QUrl("about:blank")).isEmpty());
        QVERIFY(ForgetSites::siteOfUrl(QUrl("file:///c:/x.html")).isEmpty());
        bool state = false;
        QVERIFY(f.toggleUrl(QUrl("https://shop.example.com/cart"), &state));
        QVERIFY(state);
        QVERIFY(f.containsUrl(QUrl("https://example.com/")));           // the whole site
        QVERIFY(f.containsUrl(QUrl("https://other.example.com/x")));
        QVERIFY(!f.containsUrl(QUrl("https://notexample.com/")));
        QVERIFY(f.toggleUrl(QUrl("https://example.com/"), &state));
        QVERIFY(!state);
        QCOMPARE(f.count(), 0);
        QVERIFY(!f.toggleUrl(QUrl("about:blank")));
        // validation of manually added names
        QVERIFY(!f.add("not a site"));
        QVERIFY(!f.add("localhost"));
        QVERIFY(!f.add("a..b"));
        QVERIFY(!f.add("-bad.example"));
        QVERIFY(f.add("  GOOD.Example "));
        QVERIFY(f.contains("good.example"));
        QVERIFY(f.add("good.example"));  // already present
        QCOMPARE(f.count(), 1);
        for (int i = 0; i < ForgetSites::MaxSites + 20; ++i) f.add(QString("site%1.example").arg(i));
        QCOMPARE(f.count(), ForgetSites::MaxSites);
        QVERIFY(!f.add("one-more.example"));  // the list is capped
        // persistence ignores junk entries
        QTemporaryDir dir;
        const QString path = dir.filePath("forget.json");
        QVERIFY(f.saveToFile(path));
        ForgetSites g;
        QVERIFY(g.loadFromFile(path));
        QCOMPARE(g.count(), f.count());
        QVERIFY(g.contains("good.example"));
        QFile junk(path);
        QVERIFY(junk.open(QIODevice::WriteOnly | QIODevice::Truncate));
        junk.write("{\"sites\":[\"ok.example\",\"<script>\",42,\"x y.example\"]}");
        junk.close();
        ForgetSites h;
        QVERIFY(h.loadFromFile(path));
        QCOMPARE(h.sites(), QStringList{"ok.example"});
        QVERIFY(!h.loadFromFile(dir.filePath("none.json")));
        QVERIFY(storageWipeScript().contains("localStorage.clear()"));
        QVERIFY(storageWipeScript().contains("indexedDB"));
    }

    void subscriptionUrlsAreRestrictedToPublicHttps()
    {
        const auto ok = [](const char *u) { return SubscriptionStore::isAllowedUrl(QUrl(QString::fromLatin1(u))); };
        QVERIFY(ok("https://easylist.to/easylist/easylist.txt"));
        QVERIFY(ok("https://pgl.yoyo.org/adservers/serverlist.php?hostformat=hosts&showintro=0"));
        QVERIFY(ok("https://example.org:443/list.txt"));
        QVERIFY(ok("https://8.8.8.8/list.txt"));
        for (const char *bad : {"http://example.org/list.txt", "ftp://example.org/l", "file:///etc/passwd", "https://localhost/l",
                                "https://foo.localhost/l", "https://printer.local/l", "https://intranet/l", "https://10.0.0.5/l",
                                "https://192.168.1.1/l", "https://172.20.0.1/l", "https://127.0.0.1/l", "https://169.254.169.254/latest/meta-data",
                                "https://[::1]/l", "https://[fd00::1]/l", "https://user:pw@example.org/l", "https://example.org:8443/l",
                                "https://example.org:22/l", "javascript:alert(1)", "https://"}) {
            QVERIFY2(!ok(bad), bad);
        }
        QVERIFY(!SubscriptionStore::isAllowedUrl(QUrl("https://example.org/" + QString(600, 'a'))));
        QVERIFY(!SubscriptionStore::isAllowedUrl(QUrl()));
    }

    void subscriptionScheduleAndPersistence()
    {
        using Kind = Subscription::Kind;
        SubscriptionStore store;
        QCOMPARE(store.items().size(), 3);                    // presets, all off
        for (const Subscription &s : store.items()) QVERIFY(!s.enabled);
        QVERIFY(store.dueIds(1000).isEmpty());                // nothing is downloaded until the user opts in
        QVERIFY(store.setEnabled("urlhaus", true));
        QVERIFY(!store.setEnabled("nope", true));
        const qint64 hour = 3600 * 1000;
        QCOMPARE(store.dueIds(hour), QStringList{"urlhaus"});  // enabled, never tried: due now
        store.markResult("urlhaus", 10 * hour, true, "ok: 100");
        QVERIFY(store.dueIds(10 * hour + 23 * hour).isEmpty());                // 24 h interval
        QCOMPARE(store.dueIds(10 * hour + 24 * hour), QStringList{"urlhaus"});
        store.markResult("urlhaus", 40 * hour, false, "timeout");              // failure: retry after an hour, not a day
        QVERIFY(store.dueIds(40 * hour + 30 * 60 * 1000).isEmpty());
        QCOMPARE(store.dueIds(41 * hour), QStringList{"urlhaus"});
        QVERIFY(store.dueIds(39 * hour).contains("urlhaus"));                  // clock went back: do not wait for ever
        store.setIntervalHours(168);
        QCOMPARE(store.intervalHours(), 168);
        store.setIntervalHours(7);
        QCOMPARE(store.intervalHours(), 24);                                   // only the offered intervals

        // custom lists
        QVERIFY(store.addCustom("x", QUrl("http://example.org/l"), Kind::Ads).isEmpty());          // not https
        QVERIFY(store.addCustom("x", QUrl("https://10.1.1.1/l"), Kind::Ads).isEmpty());            // private
        const QString id = store.addCustom("  My   list ", QUrl("https://lists.example.org/a.txt"), Kind::Malicious);
        QVERIFY(!id.isEmpty());
        QVERIFY(store.addCustom("dup", QUrl("https://lists.example.org/a.txt"), Kind::Ads).isEmpty());  // duplicate address
        QCOMPARE(store.find(id)->name, QString("My list"));
        QVERIFY(store.find(id)->enabled && store.find(id)->custom);
        QVERIFY(!store.remove("easylist"));                                    // presets stay
        // persistence: presets keep their address from the program, saved state is laid over them
        SubscriptionStore loaded;
        QVERIFY(loaded.loadJson(store.toJson()));
        QCOMPARE(loaded.items().size(), 4);
        QVERIFY(loaded.find("urlhaus")->enabled);
        QCOMPARE(loaded.find("urlhaus")->lastStatus, QString("timeout"));
        QVERIFY(loaded.find(id)->kind == Kind::Malicious);
        QVERIFY(loaded.remove(id));
        QCOMPARE(loaded.items().size(), 3);
        // a tampered file cannot redirect a preset or add an unsafe address
        SubscriptionStore evil;
        QVERIFY(evil.loadJson("{\"v\":1,\"interval\":6,\"items\":[{\"id\":\"easylist\",\"url\":\"https://evil.example/x\",\"on\":true},"
                              "{\"id\":\"c1\",\"custom\":true,\"url\":\"https://127.0.0.1/x\",\"on\":true},"
                              "{\"id\":\"c2\",\"custom\":true,\"url\":\"http://ok.example/x\",\"on\":true}, 5]}"));
        QCOMPARE(evil.items().size(), 3);
        QCOMPARE(evil.find("easylist")->url.host(), QString("easylist.to"));
        QVERIFY(evil.find("easylist")->enabled);
        QCOMPARE(evil.intervalHours(), 6);
        QVERIFY(!evil.loadJson("garbage"));
    }

    void vaultImportsPythonVector()
    {
        const QByteArray vector =
            R"({"format":"dmu-vault","v":1,"kdf":"PBKDF2-HMAC-SHA256","iter":100000,"salt":"AAECAwQFBgcICQoLDA0ODw==","iv":"ZGVmZ2hpamtsbW5v","ct":"on8XBMV5n5FCtAliOz6ROsr+DI4Fy+457nW5dBG5ZHWxRQvxZVFP4PMUGiosy0d01wSa39ySPoNC4bBb9tjaLt0jRxeq89TnwOZ72LolBvJuI0vedzRbgjrZAbeg6sHTkjWyvlKxcKErVsWWyFLtI2Mz"})";
        const auto r = vault_crypto::importVault(vector, "correct horse battery");
        QVERIFY(std::holds_alternative<QList<VaultItem>>(r));
        const auto items = std::get<QList<VaultItem>>(r);
        QCOMPARE(items.size(), 1);
        QCOMPARE(items[0].host, QString("example.com"));
        QCOMPARE(items[0].username, QString("anna"));
        QCOMPARE(items[0].password, QString::fromUtf8("S3cret!Пароль"));
        QCOMPARE(items[0].timeMillis, qint64(1700000000000));

        QVERIFY(std::holds_alternative<vault_crypto::WrongPassphrase>(vault_crypto::importVault(vector, "wrong passphrase")));
        QByteArray tampered = vector;
        tampered.replace("on8XBMV5", "on8XBMV6");
        QVERIFY(std::holds_alternative<vault_crypto::WrongPassphrase>(vault_crypto::importVault(tampered, "correct horse battery")));
    }
    void vaultRoundTrip()
    {
        const QList<VaultItem> items{{"example.com", "anna", QString::fromUtf8("п@роль"), 1}, {"b.org", "", "x", 2}};
        const QString file = vault_crypto::exportVault(items, "long enough pass", 100000);
        QVERIFY(!file.isEmpty());
        const auto r = vault_crypto::importVault(file.toUtf8(), "long enough pass");
        QVERIFY(std::holds_alternative<QList<VaultItem>>(r));
        QCOMPARE(std::get<QList<VaultItem>>(r).size(), 2);
        QCOMPARE(std::get<QList<VaultItem>>(r)[0].password, items[0].password);
        QVERIFY(vault_crypto::exportVault(items, "short", 100000).isEmpty());
        QVERIFY(vault_crypto::exportVault(items, "long enough pass", 10).isEmpty());
        QVERIFY(file != vault_crypto::exportVault(items, "long enough pass", 100000)); // random salt/IV
    }
    void vaultRejectsGarbage()
    {
        for (const char *text : {"", "{}", R"({"format":"dmu-vault","v":1,"iter":5,"salt":"","iv":"","ct":""})",
                                 R"({"format":"dmu-vault","v":1,"iter":100000,"salt":"!!","iv":"x","ct":"y"})",
                                 R"({"format":"dmu-vault","v":1,"iter":999999999,"salt":"AA==","iv":"AA==","ct":"AA=="})"}) {
            QVERIFY2(std::holds_alternative<vault_crypto::Invalid>(vault_crypto::importVault(text, "long enough pass")), text);
        }
    }
};

QTEST_GUILESS_MAIN(PrivacyTest)
#include "test_privacy.moc"
