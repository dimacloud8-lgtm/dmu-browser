#include "data/permission_store.h"
#include "privacy/password_audit.h"
#include "privacy/permission_ledger.h"
#include "privacy/privacy_score.h"
#include "privacy/privacy_stats.h"
#include "privacy/qr_content.h"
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
