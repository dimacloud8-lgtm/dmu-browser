#include "sync/cloud_sync.h"

#include <QtTest>

using namespace dmu::sync;

namespace {
constexpr qint64 Now = 1800001000000LL;
constexpr qint64 Day = 24LL * 3600 * 1000;

Record rec(const QString &url, qint64 time, const QString &title = "t") { return {url, title, time}; }

Local local(const QList<Record> &bookmarks = {}, const QList<Record> &history = {}, const QList<Tab> &tabs = {},
            const dmu::Settings &settings = {})
{
    return {bookmarks, history, tabs, settings};
}

// Файл, створений Android-версією (SyncEnvelope.seal), парольна фраза "interop-passphrase".
const QByteArray KotlinFile = QByteArrayLiteral(R"JSON({"format":"dmu-sync","v":1,"kdf":"PBKDF2-HMAC-SHA256","iter":100000,"salt":"eIt5qSTPFRsy3t7s2dqUOw==","iv":"RnmLkQDGZwc/XGZX","ct":"o/rzoOHFARCqCtNtvzWATG/wbAfW7I7WGXCV4rEhAQsdiPtUWXiybKURh1zcprvShHwAjYHUJiRReHNiVTozyOFbrfTNTPpMMowqJn8IivKo1UfL2zghqs5G14k/KDrfzEu3p4t5kxvVtQIzaEPo8qqYInjTyFMVVUChykB8dQFHS4SY+7ZsTxv/NKvVsAsLTWhhqnj3kMUgT3Zdnmn4hIoTSpjDXczEFrHDEhrd9lO1srqo7M8A/x75HNnNBjHj35Ho5/jZqD2HpivozgSNIv6+DBJwkxk7Hfc1KNzMLXgxehjNW8I1pAhrlwt10DaU/+Lcy9lsuUdyWizgUIQBmpHQNZB9GyLXCIUnVdltf4jojeA+kUbc92MxXVeeYjJ9lx6v0e2XKpXAPG2qONdFmrKnwA1pVYtvyKYal6/9QkqQxx5kD96wP8fqQ3Ak5cAsaL0SXmr9vQUsyOgBvo/b/ZWObQrnjQQwbTJwc9vElD9r+8N91jtE1JH5JMSArSSFlDFpKcSSQlZTfstU39Jm6fYvLjKczd092R2dIi4Ik6H84oyc3gNo2stTjj+A31sTp298XqYP0liWcj6hOtGDCiZWp4Zih0XJ9PQhCpfUk4y9SinSPCBEWEBmpPtKcL/uN3EV1NEnfuRqyFkcGn+d2hVKMMXpfhl0EuJXtja/q+fKcNBzdg1gvNKyIjlPQ4iGVaoQV+FcLkDaMzjJTDPPCw=="})JSON");
} // namespace

class SyncTest : public QObject
{
    Q_OBJECT

private slots:
    // ---------- шифрування ----------
    void envelopeRoundTripAndWrongPassphrase()
    {
        const QByteArray file = seal("{\"a\":1}", "correct horse", MinIterations);
        QVERIFY(!file.isEmpty());
        const auto ok = open(file, "correct horse");
        QVERIFY(std::holds_alternative<QByteArray>(ok));
        QCOMPARE(std::get<QByteArray>(ok), QByteArray("{\"a\":1}"));
        QVERIFY(std::holds_alternative<WrongPassphrase>(open(file, "wrong passphrase")));
        QVERIFY(!file.contains("\"a\""));
    }

    void envelopeFreshSaltAndRejectsBadInput()
    {
        QVERIFY(seal("x", "passphrase1", MinIterations) != seal("x", "passphrase1", MinIterations));
        QVERIFY(seal("x", "short", MinIterations).isEmpty());
        QVERIFY(seal("x", "passphrase1", 5).isEmpty());
        QVERIFY(std::holds_alternative<Invalid>(open("not json", "passphrase1")));
        QVERIFY(std::holds_alternative<Invalid>(open(R"({"format":"dmu-vault","v":1})", "passphrase1")));
        QVERIFY(std::holds_alternative<Invalid>(open(R"({"format":"dmu-sync","v":1,"iter":5,"salt":"","iv":"","ct":""})", "passphrase1")));
        QByteArray file = seal("secret", "passphrase1", MinIterations);
        file.replace("\"ct\":\"", "\"ct\":\"AAAA");
        const auto bad = open(file, "passphrase1");
        QVERIFY(std::holds_alternative<WrongPassphrase>(bad) || std::holds_alternative<Invalid>(bad));
    }

    // ---------- сумісність з Android ----------
    void opensFileWrittenByAndroid()
    {
        const auto opened = open(KotlinFile, "interop-passphrase");
        QVERIFY(std::holds_alternative<QByteArray>(opened));
        const auto snap = Snapshot::fromJson(std::get<QByteArray>(opened));
        QVERIFY(snap);
        QCOMPARE(snap->bookmarks.size(), 2);
        const auto live = std::find_if(snap->bookmarks.begin(), snap->bookmarks.end(), [](const Bookmark &b) { return !b.deleted; });
        QVERIFY(live != snap->bookmarks.end());
        QCOMPARE(live->url, QString("https://kotlin.example/a"));
        QCOMPARE(live->title, QString::fromUtf8("Закладка з Android"));
        QCOMPARE(live->time, 1800000000123LL);
        QCOMPARE(snap->history.first().title, QString::fromUtf8("Історія"));
        QCOMPARE(snap->devices.value("0123456789abcdef").name, QString("Pixel"));
        QCOMPARE(snap->devices.value("0123456789abcdef").tabs.size(), 1);
        QVERIFY(snap->settings);
        QCOMPARE(snap->settings->values.value("themeMode").toString(), QString("dark"));
        QCOMPARE(snap->settings->values.value("textZoom").toInt(), 130);
        QVERIFY(std::holds_alternative<WrongPassphrase>(open(KotlinFile, "other-passphrase")));
    }

    // Файл для Android-тесту (CloudSyncTest.opensFileWrittenByWindows): вивід друкується при запуску з DMU_PRINT_FIXTURE=1.
    void printsFixtureForAndroid()
    {
        if (qEnvironmentVariableIsEmpty("DMU_PRINT_FIXTURE")) QSKIP("fixture generation only");
        Snapshot s;
        s.bookmarks = {{"https://windows.example/a", QString::fromUtf8("Закладка з Windows"), 1800000000111LL, false}};
        s.settings = SettingsBlock{1800000000222LL, QJsonObject{{"themeMode", "light"}, {"downloadParts", 6}}};
        qInfo().noquote() << "FIXTURE=" + QString::fromLatin1(seal(s.toJson(), "interop-passphrase", MinIterations));
    }

    // ---------- знімок ----------
    void snapshotRoundTrip()
    {
        Snapshot s;
        s.bookmarks = {{"https://a.com/", "A", 5, false}, {"https://b.com/", "", 9, true}};
        s.history = {{"https://h.com/", "H", 7}};
        s.devices.insert("0123456789abcdef", Device{"Pixel", 11, {{"https://t.com/", "T"}}});
        s.settings = SettingsBlock{3, QJsonObject{{"themeMode", "dark"}}};
        const auto back = Snapshot::fromJson(s.toJson());
        QVERIFY(back);
        QCOMPARE(back->bookmarks.size(), 2);
        QVERIFY(std::any_of(back->bookmarks.begin(), back->bookmarks.end(), [](const Bookmark &b) { return b.deleted && b.url == "https://b.com/"; }));
        QCOMPARE(back->history.first().title, QString("H"));
        QCOMPARE(back->devices.value("0123456789abcdef").name, QString("Pixel"));
        QCOMPARE(back->settings->values.value("themeMode").toString(), QString("dark"));
    }

    void untrustedContentIsFiltered()
    {
        const QByteArray json = "{\"format\":\"dmu-sync-data\",\"v\":1," "\"bookmarks\":[{\"url\":\"javascript:alert(1)\",\"title\":\"x\",\"time\":1},{\"url\":\"file:///etc/passwd\",\"title\":\"x\",\"time\":1},{\"url\":\"https://ok.com/\",\"title\":\"ok\",\"time\":1}]," "\"history\":[{\"url\":\"data:text/html,hi\",\"time\":1}]," "\"devices\":{\"../evil\":{\"name\":\"x\",\"time\":1,\"tabs\":[]},\"abcdef0123\":{\"name\":\"ok\",\"time\":1,\"tabs\":[{\"url\":\"ftp://x/\",\"title\":\"x\"}]}}," "\"settings\":{\"time\":1,\"values\":{\"themeMode\":\"dark\",\"torSocks\":\"evil:1\",\"aiConsent\":true}}}";
        const auto snap = Snapshot::fromJson(json);
        QVERIFY(snap);
        QCOMPARE(snap->bookmarks.size(), 1);
        QCOMPARE(snap->bookmarks.first().url, QString("https://ok.com/"));
        QVERIFY(snap->history.isEmpty());
        QCOMPARE(snap->devices.keys(), QStringList{"abcdef0123"});
        QVERIFY(snap->devices.value("abcdef0123").tabs.isEmpty());
        QCOMPARE(snap->settings->values.keys(), QStringList{"themeMode"});
        QVERIFY(!Snapshot::fromJson(R"({"format":"x","v":1})"));
        QVERIFY(!Snapshot::fromJson("[]"));
    }

    // ---------- злиття ----------
    void mergeCommutativeIdempotent()
    {
        Snapshot a, b;
        a.bookmarks = {{"https://a.com/", "A1", Now - 10, false}, {"https://c.com/", "", Now - 5, true}};
        a.history = {{"https://h.com/", "H", 5}};
        a.devices.insert("0123456789abcdef", Device{"A", Now, {}});
        a.settings = SettingsBlock{4, QJsonObject{{"themeMode", "dark"}}};
        b.bookmarks = {{"https://a.com/", "A2", Now - 4, false}, {"https://c.com/", "C", Now - 8, false}};
        b.history = {{"https://h.com/", "H2", 8}, {"https://z.com/", "Z", 1}};
        b.devices.insert("fedcba9876543210", Device{"B", Now, {}});
        b.settings = SettingsBlock{4, QJsonObject{{"themeMode", "light"}}};
        const QByteArray ab = merge(a, b, Now).toJson();
        QCOMPARE(merge(b, a, Now).toJson(), ab);
        QCOMPARE(merge(*Snapshot::fromJson(ab), b, Now).toJson(), ab);
    }

    void newerWinsAndTombstoneRules()
    {
        Snapshot a, b;
        a.bookmarks = {{"https://a.com/", "old", Now - 100, false}, {"https://c.com/", "c", Now - 50, false}, {"https://d.com/", "", Now - 50, true}};
        b.bookmarks = {{"https://a.com/", "new", Now - 90, false}, {"https://c.com/", "", Now - 10, true}, {"https://d.com/", "back", Now - 40, false}};
        const Snapshot m = merge(a, b, Now);
        QHash<QString, Bookmark> byUrl;
        for (const Bookmark &x : m.bookmarks) byUrl.insert(x.url, x);
        QCOMPARE(byUrl["https://a.com/"].title, QString("new"));
        QVERIFY(byUrl["https://c.com/"].deleted);
        QVERIFY(!byUrl["https://d.com/"].deleted);
    }

    void pruningAndCaps()
    {
        Snapshot a;
        a.bookmarks = {{"https://a.com/", "", Now - 100 * Day, true}, {"https://b.com/", "", Now - Day, true}};
        a.devices.insert("0123456789abcdef", Device{"old", Now - 70 * Day, {}});
        a.devices.insert("fedcba9876543210", Device{"new", Now, {}});
        for (int i = 1; i <= MaxHistory + 50; ++i) a.history.append({QString("https://h.com/%1").arg(i), "", i});
        const Snapshot m = merge(a, {}, Now);
        QCOMPARE(m.bookmarks.size(), 1);
        QCOMPARE(m.bookmarks.first().url, QString("https://b.com/"));
        QCOMPARE(m.devices.keys(), QStringList{"fedcba9876543210"});
        QCOMPARE(m.history.size(), MaxHistory);
        QCOMPARE(m.history.first().time, qint64(MaxHistory + 50));
    }

    // ---------- налаштування ----------
    void settingsAllowlistAndApply()
    {
        const QJsonObject extracted = extractSettings(dmu::Settings{});
        for (auto it = extracted.constBegin(); it != extracted.constEnd(); ++it) QVERIFY2(syncedSettingKeys().contains(it.key()), qPrintable(it.key()));
        for (const char *forbidden : {"aiConsent", "aiModel", "torSocks", "ttsVoice", "profiles", "clearDataOnExit", "startBackground", "httpsExceptions"}) {
            QVERIFY2(!syncedSettingKeys().contains(forbidden), forbidden);
        }
        dmu::Settings base;
        const auto applied = applySettings(base, QJsonObject{{"textZoom", 9999}, {"themeMode", "dark"}, {"accentColor", "bad"},
                                                           {"downloadParts", 99}, {"searchEngine", "javascript:x"},
                                                           {"homepage", "file:///c:/x"}, {"clearDataOnExit", true}});
        QCOMPARE(applied.themeMode, QString("dark"));
        QCOMPARE(applied.accentColor, base.accentColor);
        QCOMPARE(applied.downloadParts, 8);
        const auto video = applySettings(base, QJsonObject{{"videoRate", 9999}, {"videoAutoFullscreen", true}, {"videoGestures", false}});
        QCOMPARE(video.videoRate, 300);
        QVERIFY(video.videoAutoFullscreen);
        QVERIFY(!video.videoGestures);
        QCOMPARE(applied.searchEngine, base.searchEngine);
        QCOMPARE(applied.homepage, base.homepage);
        QCOMPARE(applied.clearDataOnExit, base.clearDataOnExit);
    }

    // ---------- обчислення ----------
    void firstSyncUploadsWhenCloudEmpty()
    {
        const State st = State::create();
        QCOMPARE(st.deviceId.size(), 16);
        const Outcome out = syncOnce(local({rec("https://a.com/", 5)}, {rec("https://h.com/", 6)}, {{"https://t.com/", "T"}}), std::nullopt, st, {}, Now, "PC");
        QCOMPARE(out.toWrite.bookmarks.size(), 1);
        QCOMPARE(out.toWrite.devices.value(st.deviceId).tabs.size(), 1);
        QVERIFY(out.toWrite.settings);
        QVERIFY(!out.settings);
        QVERIFY(out.state.syncedBookmarks.contains("https://a.com/"));
    }

    void deletionPropagates()
    {
        const Options opts{true, false, false, false};
        const State a = State::create(), b = State::create();
        const Outcome a1 = syncOnce(local({rec("https://x.com/", 100)}), std::nullopt, a, opts, Now, "A");
        const Outcome b1 = syncOnce(local(), a1.toWrite, b, opts, Now + 1, "B");
        QCOMPARE(b1.bookmarksLive.size(), 1);
        const Outcome b2 = syncOnce(local(), b1.toWrite, b1.state, opts, Now + 2, "B");
        QVERIFY(b2.toWrite.bookmarks.first().deleted);
        const Outcome a2 = syncOnce(local({rec("https://x.com/", 100)}), b2.toWrite, a1.state, opts, Now + 3, "A");
        QVERIFY(a2.bookmarksRemoved.contains("https://x.com/"));
        QCOMPARE(a2.stats.bookmarksRemoved, 1);
    }

    void clearedHistoryPropagatesAndKeepsNewerEntries()
    {
        const Options opts{false, true, false, false};
        const State a = State::create(), b = State::create();
        const auto old = rec("https://old.com/", 100);
        const Outcome a1 = syncOnce(local({}, {old}), std::nullopt, a, opts, Now, "A");
        const Outcome b1 = syncOnce(local({}, {old}), a1.toWrite, b, opts, Now + 1, "B");
        QCOMPARE(b1.historyClearedBefore, qint64(0));
        State cleared = b1.state;
        cleared.historyClearedMs = Now + 10;  // B очистила історію
        const Outcome b2 = syncOnce(local(), b1.toWrite, cleared, opts, Now + 11, "B");
        QCOMPARE(b2.toWrite.historyClearedMs, Now + 10);
        QVERIFY(b2.toWrite.history.isEmpty());
        const auto fresh = rec("https://fresh.com/", Now + 20);
        const Outcome a2 = syncOnce(local({}, {old, fresh}), b2.toWrite, a1.state, opts, Now + 21, "A");
        QCOMPARE(a2.historyClearedBefore, Now + 10);
        QCOMPARE(a2.historyLive.size(), 1);
        QCOMPARE(a2.historyLive.first().url, QStringLiteral("https://fresh.com/"));
        const Outcome a3 = syncOnce(local({}, {fresh}), a2.toWrite, a2.state, opts, Now + 22, "A");
        QCOMPARE(a3.historyClearedBefore, qint64(0));  // вдруге мітка не застосовується

        // JSON: мітка переживає запис/читання, застарілі записи відкидаються; формат спільний з Android
        const auto parsed = Snapshot::fromJson(QByteArrayLiteral("{\"format\":\"dmu-sync-data\",\"v\":1,\"history\":[{\"url\":\"https://a.com/\",\"title\":\"\",\"time\":50},{\"url\":\"https://b.com/\",\"title\":\"\",\"time\":500}],\"historyCleared\":100}"));
        QVERIFY(parsed);
        QCOMPARE(parsed->historyClearedMs, qint64(100));
        QCOMPARE(parsed->history.size(), 1);
        QCOMPARE(Snapshot::fromJson(parsed->toJson())->historyClearedMs, qint64(100));
        QCOMPARE(Snapshot::fromJson(Snapshot().toJson())->historyClearedMs, qint64(0));
        State st = State::create();
        st.historyClearedMs = 77;
        QCOMPARE(State::fromJson(st.toJson()).historyClearedMs, qint64(77));

        // вимкнена історія не приймає й не відправляє мітку
        State off = State::create();
        off.historyClearedMs = Now;
        Snapshot remote;
        remote.historyClearedMs = Now + 5;
        const Outcome o = syncOnce(local(), remote, off, Options{true, false, false, false}, Now + 6, "A");
        QCOMPARE(o.state.historyClearedMs, Now);
        QCOMPARE(o.historyClearedBefore, qint64(0));
    }

    void deletedHistoryPeriodPropagatesOnlyInsideTheRange()
    {
        const Options opts{false, true, false, false};
        const State a = State::create(), b = State::create();
        const auto inside = rec("https://in.com/", 1000), outside = rec("https://out.com/", 5000);
        const Outcome a1 = syncOnce(local({}, {inside, outside}), std::nullopt, a, opts, Now, "A");
        const Outcome b1 = syncOnce(local({}, {inside, outside}), a1.toWrite, b, opts, Now + 1, "B");
        QVERIFY(b1.historyRangesToApply.isEmpty());
        State marked = b1.state;
        marked.historyRanges.append({500, 2000, Now + 5});
        const Outcome b2 = syncOnce(local({}, {outside}), b1.toWrite, marked, opts, Now + 6, "B");
        QCOMPARE(b2.toWrite.history.size(), 1);
        QCOMPARE(b2.toWrite.history.first().url, QStringLiteral("https://out.com/"));
        const Outcome a2 = syncOnce(local({}, {inside, outside}), b2.toWrite, a1.state, opts, Now + 7, "A");
        QCOMPARE(a2.historyRangesToApply.size(), 1);
        QCOMPARE(a2.historyLive.size(), 1);
        QCOMPARE(a2.historyLive.first().url, QStringLiteral("https://out.com/"));
        const Outcome a3 = syncOnce(local({}, {outside}), a2.toWrite, a2.state, opts, Now + 8, "A");
        QVERIFY(a3.historyRangesToApply.isEmpty());  // вдруге не застосовується
        const auto again = rec("https://in.com/", Now + 20);  // відвідано після видалення
        const Outcome a4 = syncOnce(local({}, {again}), a3.toWrite, a3.state, opts, Now + 21, "A");
        QCOMPARE(a4.toWrite.history.size(), 2);

        Snapshot old;
        old.historyRanges.append({1, 2, 0});
        QVERIFY(merge(old, Snapshot(), Now).historyRanges.isEmpty());  // TTL
        Snapshot withRange;
        withRange.historyRanges.append({5, 9, Now});
        const auto back = Snapshot::fromJson(withRange.toJson());
        QVERIFY(back);
        QCOMPARE(back->historyRanges.size(), 1);
        QVERIFY(back->historyRanges.first() == (HistoryRange{5, 9, Now}));
        QVERIFY(Snapshot::fromJson(QByteArrayLiteral("{\"format\":\"dmu-sync-data\",\"v\":1,\"historyRanges\":[{\"from\":9,\"to\":1,\"at\":1},5]}"))->historyRanges.isEmpty());
        State st = State::create();
        st.historyRanges.append({5, 9, 3});
        QCOMPARE(State::fromJson(st.toJson()).historyRanges.size(), 1);
    }

    void disabledCategoriesNeitherSendNorReceive()
    {
        Snapshot remote;
        remote.bookmarks = {{"https://r.com/", "R", 5, false}};
        remote.settings = SettingsBlock{99, QJsonObject{{"themeMode", "dark"}}};
        const Outcome out = syncOnce(local({rec("https://l.com/", 1)}), remote, State::create(), {false, false, false, false}, Now, "A");
        QVERIFY(!out.applyBookmarks && !out.applyHistory && !out.settings);
        QCOMPARE(out.toWrite.bookmarks.size(), 1);
        QCOMPARE(out.toWrite.bookmarks.first().url, QString("https://r.com/"));
        QCOMPARE(out.toWrite.settings->time, qint64(99));
    }

    void cloudSettingsWinOnFirstSync()
    {
        Snapshot remote;
        remote.settings = SettingsBlock{50, QJsonObject{{"themeMode", "dark"}, {"sleepAfterMinutes", 30}, {"ttsRate", 150}}};
        const Outcome out = syncOnce(local(), remote, State::create(), {}, Now, "New");
        QVERIFY(out.settings);
        QCOMPARE(out.settings->themeMode, QString("dark"));
        QCOMPARE(out.settings->sleepAfterMinutes, 30);
        QCOMPARE(out.state.settingsTime, qint64(50));
        QVERIFY(out.toWrite.settings->values.contains("ttsRate")); // ключ Android збережено у файлі
    }

    void localSettingsChangeWinsAfterFirstSync()
    {
        dmu::Settings light, dark;
        light.themeMode = "light";
        dark.themeMode = "dark";
        const Outcome first = syncOnce(local({}, {}, {}, light), std::nullopt, State::create(), {}, Now, "A");
        const Outcome second = syncOnce(local({}, {}, {}, dark), first.toWrite, first.state, {}, Now + 10, "A");
        QVERIFY(!second.settings);
        QCOMPARE(second.toWrite.settings->values.value("themeMode").toString(), QString("dark"));
    }

    void partialRemoteSettingsDoNotRetriggerApply()
    {
        dmu::Settings dark;
        dark.themeMode = "dark";
        const Outcome first = syncOnce(local({}, {}, {}, dark), std::nullopt, State::create(), {}, Now, "A");
        Snapshot remote;
        remote.settings = SettingsBlock{Now + 100, QJsonObject{{"themeMode", "dark"}}};
        const Outcome second = syncOnce(local({}, {}, {}, dark), remote, first.state, {}, Now + 200, "A");
        QVERIFY(!second.settings);
        QVERIFY(!second.stats.settingsApplied);
    }

    void otherDevicesListed()
    {
        const State me = State::create();
        Snapshot remote;
        remote.devices.insert("0123456789abcdef", Device{"Phone", Now, {{"https://t.com/", "T"}}});
        remote.devices.insert("fedcba9876543210", Device{"Empty", Now, {}});
        const Outcome out = syncOnce(local({}, {}, {{"https://mine.com/", "M"}}), remote, me, {}, Now, "Me");
        const auto others = otherDevices(out.toWrite, me.deviceId);
        QCOMPARE(others.size(), 1);
        QCOMPARE(others.first().second.name, QString("Phone"));
    }

    // ---------- стан і конфігурація ----------
    void stateAndConfigRoundTrip()
    {
        State st;
        st.deviceId = "0123456789abcdef";
        st.syncedBookmarks = {"https://a.com/"};
        st.tombstones = {{"https://b.com/", {}, 7, true}};
        st.settingsHash = "h";
        st.settingsTime = 5;
        st.lastSyncMs = 9;
        const State back = State::fromJson(st.toJson());
        QCOMPARE(back.deviceId, st.deviceId);
        QVERIFY(back.syncedBookmarks.contains("https://a.com/"));
        QCOMPARE(back.tombstones.first().time, qint64(7));
        QCOMPARE(State::fromJson("garbage").deviceId.size(), 16);

        Config cfg;
        cfg.enabled = true;
        cfg.folder = "C:/Sync";
        cfg.options.history = false;
        cfg.autoSync = false;
        cfg.intervalMinutes = 1;
        const Config c2 = Config::fromJson(cfg.toJson());
        QVERIFY(c2.enabled);
        QVERIFY(!c2.options.history);
        QVERIFY(!c2.autoSync);
        QCOMPARE(c2.intervalMinutes, 5);
    }
};

QTEST_GUILESS_MAIN(SyncTest)
#include "test_sync.moc"
