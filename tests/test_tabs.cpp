#include "tabs/auto_group.h"
#include "tabs/tab_archive.h"
#include "tabs/offline_catalog.h"
#include "tabs/split_layout.h"
#include "tabs/tab_groups.h"

#include "core/mouse_gestures.h"

#include <QtTest>

using namespace dmu::tabs;

class TabsTest : public QObject
{
    Q_OBJECT

private slots:
    void groupsCreateUpdateRemove()
    {
        TabGroups g;
        const auto a = g.create("  Робота  ", 9, "Офіс");
        QVERIFY(a);
        QCOMPARE(a->name, QString("Робота"));
        QCOMPARE(a->color, 1); // 9 mod 8
        QVERIFY(!g.create("   ", 0));
        QVERIFY(g.update(a->id, QString("Навчання"), std::nullopt, std::nullopt));
        QVERIFY(!g.update(a->id, QString("  "), std::nullopt, std::nullopt));
        QCOMPARE(g.get(a->id)->name, QString("Навчання"));
        QCOMPARE(g.categories(), QStringList{"Офіс"});
        QVERIFY(g.remove(a->id));
        QVERIFY(!g.get(a->id));
    }

    void groupsLimitAndJson()
    {
        TabGroups g;
        for (int i = 0; i < MaxGroups; ++i)
            QVERIFY(g.create(QString("g%1").arg(i), i));
        QVERIFY(!g.create("extra", 0));
        const TabGroups back = TabGroups::fromJson(g.toJson());
        QCOMPARE(back.groups().size(), MaxGroups);
        QCOMPARE(back.groups().first().name, QString("g0"));
    }

    void workspaceSaveFiltersAndRoundTrip()
    {
        WorkspaceStore s;
        Workspace w;
        w.id = s.newId();
        w.name = "Робота";
        w.groups = {{"A", 1, ""}};
        w.tabs = {{"https://a.com", "A", 0}, {"file:///etc/passwd", "x", -1}, {"javascript:alert(1)", "j", -1}, {"http://b.com", "B", 5}};
        w.selected = 7;
        const auto saved = s.save(w);
        QVERIFY(saved);
        QCOMPARE(saved->tabs.size(), 2);
        QCOMPARE(saved->tabs[1].group, -1); // out-of-range group index dropped
        QCOMPARE(saved->selected, 1);
        QVERIFY(s.setActive(w.id));
        const WorkspaceStore back = WorkspaceStore::fromJson(s.toJson());
        QCOMPARE(back.activeId(), w.id);
        QCOMPARE(back.get(w.id)->tabs.size(), 2);
        QVERIFY(!s.setActive("nope"));
        QVERIFY(s.remove(w.id));
        QCOMPARE(s.activeId(), QString());
    }

    void workspaceLimit()
    {
        WorkspaceStore s;
        for (int i = 0; i < MaxWorkspaces; ++i) {
            Workspace w;
            w.id = s.newId();
            w.name = "w";
            QVERIFY(s.save(w));
        }
        Workspace extra;
        extra.id = s.newId();
        QVERIFY(!s.save(extra));
    }

    void sessionFileRoundTripKeepsEverything()
    {
        Workspace session;
        session.name = "Робота";
        session.updatedAt = 1234567;
        session.groups = {{"Новини", 2, "media"}, {"Код", 5, ""}};
        session.tabs = {{"https://a.example/", "A", 0, true}, {"https://b.example/x?y=1", "B", 1, false},
                        {"https://c.example/", "C", -1, false}};
        session.selected = 1;
        const auto back = sessionFileFromJson(sessionFileToJson(session));
        QVERIFY(back);
        QCOMPARE(back->name, session.name);
        QCOMPARE(back->updatedAt, qint64(1234567));
        QCOMPARE(back->groups.size(), 2);
        QCOMPARE(back->groups[0].name, QString("Новини"));
        QCOMPARE(back->groups[1].color, 5);
        QCOMPARE(back->tabs.size(), 3);
        QCOMPARE(back->tabs[0].pinned, true);
        QCOMPARE(back->tabs[1].group, 1);
        QCOMPARE(back->tabs[2].group, -1);
        QCOMPARE(back->selected, 1);
        // pinned survives the normal workspace store as well
        WorkspaceStore store;
        session.id = "w1";
        store.save(session);
        QCOMPARE(WorkspaceStore::fromJson(store.toJson()).get("w1")->tabs[0].pinned, true);
    }

    void sessionFileRejectsAndSanitisesInput()
    {
        const auto tab = [](const QString &url, const QString &title = {}, int group = -1) {
            return QJsonObject{{"url", url}, {"title", title}, {"group", group}};
        };
        const auto file = [](const QString &format, int version, const QJsonArray &tabs, const QJsonArray &groups = {},
                             int selected = 0) {
            return QJsonDocument(QJsonObject{{"format", format}, {"v", version}, {"tabs", tabs}, {"groups", groups},
                                             {"selected", selected}}).toJson();
        };
        QVERIFY(!sessionFileFromJson("not json"));
        QVERIFY(!sessionFileFromJson(file("other", 1, {tab("https://a.example/")})));
        QVERIFY(!sessionFileFromJson(file("dmu-session", 2, {tab("https://a.example/")})));
        QVERIFY(!sessionFileFromJson(file("dmu-session", 1, {})));
        const auto s = sessionFileFromJson(file(
            "dmu-session", 1,
            {tab("javascript:alert(1)"), tab("file:///etc/passwd"), tab("about:blank"), tab("https://ok.example/", "T", 7),
             tab("http://ok2.example/", {}, 0)},
            {QJsonObject{{"name", "  spaced   out  "}, {"color", -3}}}, 99));
        QVERIFY(s);
        QCOMPARE(s->tabs.size(), 2);                       // only web pages survive
        QCOMPARE(s->tabs[0].group, -1);                    // group index out of range
        QCOMPARE(s->tabs[1].group, 0);
        QCOMPARE(s->selected, 1);                          // clamped
        QCOMPARE(s->groups[0].name, QString("spaced out"));
        QVERIFY(s->groups[0].color >= 0 && s->groups[0].color < PaletteSize);
        // size limits
        QJsonArray many;
        for (int i = 0; i < MaxSessionTabs + 50; ++i) many.append(tab(QString("https://h%1.example/").arg(i)));
        QCOMPARE(sessionFileFromJson(file("dmu-session", 1, many))->tabs.size(), MaxSessionTabs);
    }

    void autoGroupByTopicAndSite()
    {
        const auto tab = [](const char *url) { return AutoGroupTab{QUrl(QString::fromLatin1(url)), {}}; };
        const QList<AutoGroupTab> tabs{
            tab("https://www.youtube.com/watch?v=1"), tab("https://github.com/a/b"), tab("https://twitch.tv/x"),
            tab("https://stackoverflow.com/q/1"), tab("https://example.org/one"), tab("https://news.example.org/two"),
            tab("https://lonely.example/"), tab("about:blank"), tab("https://olx.ua/d/1")};
        const auto groups = suggestGroups(tabs);
        QCOMPARE(groups.size(), 3);
        QCOMPARE(groups[0].name, QString("Відео"));            // youtube + twitch
        QCOMPARE(groups[0].tabs, (QList<int>{0, 2}));
        QCOMPARE(groups[1].name, QString("Розробка"));          // github + stackoverflow
        QCOMPARE(groups[1].tabs, (QList<int>{1, 3}));
        QCOMPARE(groups[2].name, QString("example.org"));       // unknown site: one group per site
        QVERIFY(groups[2].category.isEmpty());
        QCOMPARE(groups[2].tabs, (QList<int>{4, 5}));
        QCOMPARE(groups[0].color, 0);
        QCOMPARE(groups[1].color, 1);
        // single tabs, internal pages and non-web URLs stay out; a lower minimum groups pairs of one
        QVERIFY(!suggestGroups(tabs, 5).size());
        QCOMPARE(suggestGroups({tab("https://a.example/")}, 1).size(), 0);  // never fewer than two
        // sub-domain entries and registrable domains of one topic mix
        const auto mail = suggestGroups({tab("https://mail.google.com/"), tab("https://docs.google.com/d/1"), tab("https://notion.so/p")});
        QCOMPARE(mail.size(), 1);
        QCOMPARE(mail[0].name, QString("Пошта й документи"));
        QCOMPARE(mail[0].tabs.size(), 3);
        QCOMPARE(topicOfSite("youtube.com"), QString("Відео"));
        QVERIFY(topicOfSite("unknown.example").isEmpty());
    }

    void staleTabsAreChosenCarefully()
    {
        const qint64 day = 24 * 3600 * 1000, now = 100 * day;
        const QList<StaleCandidate> tabs{
            {"https://old.example/", false, false, false, now - 10 * day},        // 0: stale
            {"https://new.example/", false, false, false, now - 2 * day},         // 1: recent
            {"https://pinned.example/", true, false, false, now - 30 * day},      // 2: pinned
            {"https://current.example/", false, true, false, now - 30 * day},     // 3: selected
            {"about:blank", false, false, true, now - 30 * day},                  // 4: internal
            {"https://unknown.example/", false, false, false, 0},                 // 5: unknown last use
            {"file:///c:/a.html", false, false, false, now - 30 * day},           // 6: not a web page
            {"https://edge.example/", false, false, false, now - 7 * day}};       // 7: exactly the limit
        QCOMPARE(selectStaleTabs(tabs, now, 7), (QList<int>{0, 7}));
        QCOMPARE(selectStaleTabs(tabs, now, 14), (QList<int>{}));
        QCOMPARE(selectStaleTabs(tabs, now, 3), (QList<int>{0, 7}));
        QVERIFY(selectStaleTabs(tabs, now, 0).isEmpty());                         // off
        QVERIFY(selectStaleTabs(tabs, now, -5).isEmpty());
        QVERIFY(selectStaleTabs({{"https://future.example/", false, false, false, now + day}}, now, 1).isEmpty());  // clock went back
    }

    void tabArchiveStoresSearchesAndLimits()
    {
        TabArchive archive;
        QVERIFY(!archive.add({"javascript:1", "x", "", 1, 1}));
        QVERIFY(!archive.add({"file:///x", "x", "", 1, 1}));
        QVERIFY(archive.add({"https://a.example/p", "  Rust   book ", "Read", 10, 5}));
        QVERIFY(archive.add({"https://b.example/q", "Qt docs", "", 20, 6}));
        QVERIFY(archive.add({"https://a.example/p", "Rust book (2)", "", 30, 7}));  // same address: refreshed, moved up
        QCOMPARE(archive.count(), 2);
        QCOMPARE(archive.recent(5).first().title, QString("Rust book (2)"));
        QCOMPARE(archive.search("rust", 10).size(), 1);
        QCOMPARE(archive.search("QT  DOCS", 10).size(), 1);                          // every word, any order, any case
        QCOMPARE(archive.search("b.example", 10).size(), 1);                         // address is searched too
        QVERIFY(archive.search("nothing", 10).isEmpty());
        QCOMPARE(archive.search("", 10).size(), 2);
        QCOMPARE(archive.search("", 1).size(), 1);
        QVERIFY(archive.remove("https://b.example/q"));
        QVERIFY(!archive.remove("https://b.example/q"));
        TabArchive loaded;
        QVERIFY(loaded.loadJson(archive.toJson()));
        QCOMPARE(loaded.count(), 1);
        QCOMPARE(loaded.recent(1).first().lastActiveMs, qint64(7));
        QVERIFY(!loaded.loadJson("nonsense"));
        QVERIFY(loaded.loadJson("{\"v\":1,\"tabs\":[{\"url\":\"javascript:alert(1)\"},{\"url\":\"https://ok.example/\",\"title\":\"ok\"},7]}"));
        QCOMPARE(loaded.count(), 1);                                                  // only web addresses survive
        for (int i = 0; i < TabArchive::MaxEntries + 40; ++i) archive.add({QString("https://h%1.example/").arg(i), "t", "", i, i});
        QCOMPARE(archive.count(), TabArchive::MaxEntries);
        QCOMPARE(archive.recent(1).first().url, QString("https://h%1.example/").arg(TabArchive::MaxEntries + 39));
    }

    void closedGroupsKeepTabsAndOrder()
    {
        ClosedGroups groups;
        QVERIFY(!groups.add({"Empty", 1, "", {}, 1}));
        QVERIFY(!groups.add({"Junk", 1, "", {{"javascript:1", "x"}, {"file:///x", "y"}}, 1}));
        QVERIFY(groups.add({"  Work  ", 3, "dev", {{"https://a.example/", "A"}, {"javascript:1", "bad"}, {"https://b.example/", " B  tab "}}, 100}));
        QVERIFY(groups.add({"", 99, "", {{"https://c.example/", "C"}}, 200}));
        QCOMPARE(groups.count(), 2);
        QCOMPARE(groups.groups().first().name, QString("Група"));                    // newest first, empty name replaced
        QCOMPARE(groups.groups().first().color, 15);                                  // colour clamped
        QCOMPARE(groups.groups().at(1).tabs.size(), 2);                               // the junk tab was dropped
        QCOMPARE(groups.groups().at(1).tabs.at(1).second, QString("B tab"));
        ClosedGroups loaded;
        QVERIFY(loaded.loadJson(groups.toJson()));
        QCOMPARE(loaded.count(), 2);
        QCOMPARE(loaded.groups().first().closedAtMs, qint64(200));
        QCOMPARE(loaded.groups().at(1).name, QString("Work"));
        const auto taken = loaded.take(1);
        QVERIFY(taken);
        QCOMPARE(taken->name, QString("Work"));
        QCOMPARE(loaded.count(), 1);                                                  // reopened groups leave the list
        QVERIFY(!loaded.take(5));
        QVERIFY(!loaded.take(-1));
        for (int i = 0; i < ClosedGroups::MaxGroups + 5; ++i) groups.add({QString("G%1").arg(i), 0, "", {{"https://x.example/", "x"}}, 300 + i});
        QCOMPARE(groups.count(), ClosedGroups::MaxGroups);
        QVERIFY(!loaded.loadJson("{}"));
    }

    void splitLayout()
    {
        SplitLayout l;
        QVERIFY(!l.active());
        l = l.opened(1, 2);
        QVERIFY(l.active());
        QVERIFY(!l.opened(3, 3).active());
        l = l.withRatio(0.95);
        QCOMPARE(l.ratio, SplitLayout::MaxRatio);
        const SplitLayout sw = l.swapped();
        QCOMPARE(sw.primaryId, qint64(2));
        QCOMPARE(sw.ratio, SplitLayout::MinRatio);
        QCOMPARE(*l.otherOf(1), qint64(2));
        QVERIFY(!l.otherOf(9));
        QVERIFY(!l.afterClosed(2).active());
        QVERIFY(l.afterClosed(9).active());
        QCOMPARE(l.toggledOrientation().orientation, SplitOrientation::TopBottom);
    }

    void offlineAddReplacesAndEvicts()
    {
        OfflineCatalog c;
        const OfflineEntry a{"a", "https://x.com/1", "t", "a.mht", 100, 10, false};
        QVERIFY(c.add(a).isEmpty());
        const auto removed = c.add({"b", "https://x.com/1", "t", "b.mht", 200, 10, false});
        QCOMPARE(removed.size(), 1);
        QCOMPARE(removed[0].id, QString("a"));
        for (int i = 0; i < OfflineCatalog::MaxEntries; ++i)
            c.add({QString("e%1").arg(i), QString("https://x.com/p%1").arg(i), "", QString("e%1.mht").arg(i), 300 + i, 1, i % 2 == 0});
        QCOMPARE(c.all().size(), OfflineCatalog::MaxEntries);
        QVERIFY(!c.findByUrl("https://x.com/1") || c.findByUrl("https://x.com/1")->id == "b");
    }

    void offlineAutoSaveAndQueue()
    {
        OfflineCatalog c;
        QVERIFY(c.addAutoHost("www.example.com"));
        QVERIFY(c.shouldAutoSave("https://news.example.com/a", 1000));
        c.add({"a", "https://news.example.com/a", "", "a.mht", 1000, 1, true});
        QVERIFY(!c.shouldAutoSave("https://news.example.com/a", 2000));
        QVERIFY(c.shouldAutoSave("https://news.example.com/a", 1000 + OfflineCatalog::AutoIntervalMs));
        QVERIFY(!c.shouldAutoSave("https://other.org/", 5000));
        QVERIFY(!c.enqueue("ftp://x"));
        QVERIFY(c.enqueue("https://q.com/"));
        QCOMPARE(c.drainPending(), QStringList{"https://q.com/"});
        QVERIFY(c.pending().isEmpty());
    }

    void offlineJsonRejectsTraversal()
    {
        const QByteArray json = QByteArrayLiteral(
            "{\"entries\":["
            "{\"id\":\"1\",\"url\":\"https://a.com\",\"file\":\"../../x.mht\"},"
            "{\"id\":\"2\",\"url\":\"https://a.com\",\"file\":\"ok.mht\"},"
            "{\"id\":\"3\",\"url\":\"file:///x\",\"file\":\"z.mht\"}],"
            "\"autoHosts\":[\"a.com\"],\"pending\":[\"https://p.com\"]}");
        const auto c = OfflineCatalog::fromJson(QJsonDocument::fromJson(json));
        QCOMPARE(c.all().size(), 1);
        QCOMPARE(c.all()[0].file, QString("ok.mht"));
        QCOMPARE(c.pending(), QStringList{"https://p.com"});
        const auto back = OfflineCatalog::fromJson(c.toJson());
        QCOMPARE(back.all().size(), 1);
    }

    void mouseGestureTrackerReducesDragToDirections()
    {
        using namespace dmu::mousegesture;
        StrokeTracker t;
        QVERIFY(t.finish().isEmpty());                      // inactive tracker
        t.begin({100, 100});
        t.move({110, 104});                                 // jitter below the threshold
        QVERIFY(t.path().isEmpty());
        t.move({60, 100});                                  // left
        t.move({20, 102});                                  // still left: no duplicate
        QCOMPARE(t.path(), QString("L"));
        t.move({20, 150});                                  // down
        QCOMPARE(t.finish(), QString("LD"));
        QVERIFY(!t.active());

        t.begin({0, 0});
        t.move({0, 50}); t.move({50, 50}); t.move({50, 0}); t.move({0, 0});   // D R U L = 4 strokes
        QCOMPARE(t.path(), QString("DRUL"));
        t.move({0, 50});                                    // fifth stroke: scribble, discarded
        QVERIFY(t.finish().isEmpty());

        t.begin({5, 5});
        t.cancel();
        QVERIFY(t.finish().isEmpty());
    }

    void mouseGestureBindings()
    {
        using namespace dmu::mousegesture;
        QCOMPARE(actionFor("L"), Action::Back);
        QCOMPARE(actionFor("DR"), Action::CloseTab);
        QCOMPARE(actionFor("LRLR"), Action::None);
        QCOMPARE(actionFor(""), Action::None);
        for (auto it = defaultBindings().cbegin(); it != defaultBindings().cend(); ++it) {
            QVERIFY(!actionId(it.value()).isEmpty());
            QCOMPARE(actionFromId(actionId(it.value())), it.value());   // ids round-trip
            QVERIFY(!actionTitle(it.value()).isEmpty());
        }
        QCOMPARE(actionFromId("nonsense"), Action::None);
    }
};

QTEST_GUILESS_MAIN(TabsTest)
#include "test_tabs.moc"
