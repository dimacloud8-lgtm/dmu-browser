#include "tabs/auto_group.h"
#include "tabs/offline_catalog.h"
#include "tabs/split_layout.h"
#include "tabs/tab_groups.h"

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
};

QTEST_GUILESS_MAIN(TabsTest)
#include "test_tabs.moc"
