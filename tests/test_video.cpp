#include "core/video.h"

#include <QFile>
#include <QtTest>

using namespace dmu::video;

class VideoTest : public QObject
{
    Q_OBJECT

private slots:
    void clampsRate()
    {
        QCOMPARE(clampRate(10), 50);
        QCOMPARE(clampRate(100), 100);
        QCOMPARE(clampRate(9999), 300);
        QCOMPARE(clampRate(-5), 50);
    }

    void stepsThroughPresetsAndStopsAtEnds()
    {
        QCOMPARE(stepRate(100, 1), 125);
        QCOMPARE(stepRate(100, -1), 75);
        QCOMPARE(stepRate(300, 1), 300);
        QCOMPARE(stepRate(50, -1), 50);
        QCOMPARE(stepRate(100, 0), 100);
        // Нетипове значення прилипає до найближчого в напрямку руху.
        QCOMPARE(stepRate(110, 1), 125);
        QCOMPARE(stepRate(110, -1), 100);
        QCOMPARE(stepRate(9999, -1), 250);
        // Повний ряд проходиться за 8 кроків.
        int v = MinRate;
        for (int i = 0; i < 8; ++i) v = stepRate(v, 1);
        QCOMPARE(v, 300);
    }

    void formatsLabels()
    {
        QCOMPARE(rateLabel(100), QString::fromUtf8("1×"));
        QCOMPARE(rateLabel(125), QString::fromUtf8("1.25×"));
        QCOMPARE(rateLabel(50), QString::fromUtf8("0.5×"));
        QCOMPARE(rateLabel(300), QString::fromUtf8("3×"));
        QCOMPARE(rateLabel(250), QString::fromUtf8("2.5×"));
        QCOMPARE(rateLabel(20), QString::fromUtf8("0.5×"));
    }

    void buildsScript()
    {
        const QString tpl = QStringLiteral("var st={auto:__AUTO__,rate:__RATE__,gestures:__GESTURES__};");
        QCOMPARE(buildScript(tpl, 150, true, false), QStringLiteral("var st={auto:true,rate:1.50,gestures:false};"));
        QCOMPARE(buildScript(tpl, 9999, false, true), QStringLiteral("var st={auto:false,rate:3.00,gestures:true};"));
    }

    void resourceTemplateHasAllPlaceholders()
    {
        QFile file(QStringLiteral(SOURCE_DIR "/resources/js/video_player.js"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString js = QString::fromUtf8(file.readAll());
        for (const QString &key : {QStringLiteral("__AUTO__"), QStringLiteral("__RATE__"), QStringLiteral("__GESTURES__")}) {
            QCOMPARE(js.count(key), 1);
        }
        const QString built = buildScript(js, 100, true, true);
        QVERIFY(!built.contains(QStringLiteral("__AUTO__")));
        QVERIFY(!built.contains(QStringLiteral("__RATE__")));
        QVERIFY(!built.contains(QStringLiteral("__GESTURES__")));
    }

    void mapsPipResults()
    {
        QVERIFY(!pipMessage("ok").isEmpty());
        QVERIFY(!pipMessage("unsupported").isEmpty());
        QVERIFY(!pipMessage("none").isEmpty());
        QVERIFY(!pipMessage("closed").isEmpty());
        QVERIFY(pipMessage("anything else").isEmpty());
    }
};

QTEST_GUILESS_MAIN(VideoTest)
#include "test_video.moc"
