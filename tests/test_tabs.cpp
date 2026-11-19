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
