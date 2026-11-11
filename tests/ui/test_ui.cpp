#include "data/url_record_store.h"
#include "ui/library_dialog.h"

#include <QApplication>
#include <QTest>
#include <QTreeWidget>

using namespace dmu;

class UiTests : public QObject
{
    Q_OBJECT

private slots:
    void historyPanelGroupsByDay()
    {
        UrlRecordStore store(QString(), 100);
        store.upsert(QUrl("https://a.example/"), "A");
        store.upsert(QUrl("https://b.example/"), "B");

        HistoryPanel panel(&store);
        auto *tree = panel.findChild<QTreeWidget *>();
        QVERIFY(tree);
        QCOMPARE(tree->topLevelItemCount(), 1);  // both visited today
        QCOMPARE(tree->topLevelItem(0)->childCount(), 2);
        QVERIFY(tree->topLevelItem(0)->text(0).startsWith(QStringLiteral("Сьогодні")));
        QCOMPARE(tree->topLevelItem(0)->child(0)->text(0), QString("B"));  // newest first
    }
    void historyPanelFollowsStore()
    {
        UrlRecordStore store(QString(), 100);
        HistoryPanel panel(&store);
        auto *tree = panel.findChild<QTreeWidget *>();
        QCOMPARE(tree->topLevelItemCount(), 0);
        store.upsert(QUrl("https://a.example/"), "A");
        QCOMPARE(tree->topLevelItemCount(), 1);
        store.clear();
        QCOMPARE(tree->topLevelItemCount(), 0);
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    UiTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "test_ui.moc"
