#include "data/url_record_store.h"
#include "net/download_manager.h"
#include "ui/library_dialog.h"
#include "ui/appearance_dialog.h"
#include "data/permission_store.h"
#include "ui/permissions_dialog.h"
#include "ui/privacy_dashboard_dialog.h"
#include "ui/qr_codec.h"
#include "privacy/stats_store.h"
#include "ui/region_selector.h"
#include "ui/screenshot_dialog.h"
#include "ui/tab_search_dialog.h"
#include "ui/theme.h"

#include <QApplication>
#include <QAbstractButton>
#include <QDateTime>
#include <QFile>
#include <QPushButton>
#include <QTableWidget>
#include <QLineEdit>
#include <QListWidget>
#include <QRadioButton>
#include <QSlider>
#include <QToolButton>
#include <QImage>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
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
    void downloadRemoval()
    {
        QTemporaryDir dir;
        const auto touch = [&](const QString &name) {
            QFile f(dir.filePath(name));
            f.open(QIODevice::WriteOnly);  // (QVERIFY cannot be used in a value-returning lambda)
            f.write("x");
            return dir.filePath(name);
        };
        const QString a = touch("a.zip"), b = touch("b.pdf"), c = touch("c.html");
        QDir().mkpath(dir.filePath("c_files"));
        touch("c_files/img.png");

        DownloadManager manager(nullptr);
        manager.addCompleted(a);
        manager.addCompleted(b);
        manager.addCompleted(c, dir.filePath("c_files"));
        QSignalSpy changed(&manager, &DownloadManager::changed);
        QCOMPARE(manager.records().size(), qsizetype(3));

        // list only: files stay (records are newest first: c, b, a)
        QCOMPARE(manager.remove({1}, false), 1);
        QCOMPARE(manager.records().size(), qsizetype(2));
        QVERIFY(QFileInfo::exists(b));

        // with files: saved page loses its resources folder too; bad/duplicate indexes ignored
        QCOMPARE(manager.remove({0, 0, 7, -1, 1}, true), 2);
        QVERIFY(manager.records().isEmpty());
        QVERIFY(!QFileInfo::exists(a));
        QVERIFY(!QFileInfo::exists(c));
        QVERIFY(!QFileInfo::exists(dir.filePath("c_files")));
        QVERIFY(QFileInfo::exists(b));  // removed from the list earlier, never deleted
        QVERIFY(changed.size() >= 2);
        QCOMPARE(manager.remove({0}, true), 0);
    }

    void themePalettesDifferAndUseAccent()
    {
        const QColor accent("#e5484d");
        const QPalette dark = theme::buildPalette(true, accent);
        const QPalette light = theme::buildPalette(false, accent);
        QVERIFY(dark.color(QPalette::Window).lightness() < 80);
        QVERIFY(light.color(QPalette::Window).lightness() > 200);
        QCOMPARE(dark.color(QPalette::Highlight), accent);
        QCOMPARE(light.color(QPalette::Highlight), accent);
        // Text must stay readable on both backgrounds.
        QVERIFY(dark.color(QPalette::Text).lightness() > 180);
        QVERIFY(light.color(QPalette::Text).lightness() < 60);
        QVERIFY(theme::effectiveDark("dark"));
        QVERIFY(!theme::effectiveDark("light"));
    }
    void themeAccentFromImage()
    {
        QImage blue(100, 100, QImage::Format_RGB32);
        blue.fill(QColor("#2060d0"));
        const QColor accent = theme::accentFromImage(blue);
        QVERIFY(accent.isValid());
        QVERIFY(accent.hue() > 200 && accent.hue() < 240);  // stays blue
        QVERIFY(accent.saturation() > 80);

        QImage grey(100, 100, QImage::Format_RGB32);
        grey.fill(QColor("#808080"));
        QVERIFY(theme::accentFromImage(grey).isValid());  // falls back to the average
        QVERIFY(!theme::accentFromImage(QImage()).isValid());
    }
    void themeBackgroundImport()
    {
        QTemporaryDir dir;
        QImage big(4000, 3000, QImage::Format_RGB32);
        big.fill(QColor("#336699"));
        QVERIFY(big.save(dir.filePath("big.png")));

        QString error;
        const QString target = dir.filePath("theme/background.jpg");
        QVERIFY2(theme::importBackground(dir.filePath("big.png"), target, &error), qPrintable(error));
        const QImage stored(target);
        QVERIFY(stored.width() <= 1920 && stored.height() <= 1200);
        QVERIFY(qAbs(stored.width() * 3 - stored.height() * 4) < 12);  // aspect ratio kept
        QVERIFY(theme::backgroundDataUrl(target).startsWith("data:image/jpeg;base64,"));

        QFile bad(dir.filePath("bad.png"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("not an image");
        bad.close();
        QVERIFY(!theme::importBackground(bad.fileName(), dir.filePath("x.jpg"), &error));
        QVERIFY(!theme::importBackground(dir.filePath("missing.png"), dir.filePath("x.jpg"), &error));
        QVERIFY(theme::backgroundDataUrl(dir.filePath("bad.png")).isEmpty());  // not a JPEG
        QVERIFY(theme::backgroundDataUrl({}).isEmpty());
    }

    void builtInBackgroundsAreResolvable()
    {
        // Every built-in id has artwork + thumbnail, and the id list matches the settings whitelist.
        QCOMPARE(theme::backgrounds().size(), builtInBackgroundIds().size() + animatedBackgroundIds().size());
        for (const auto &background : theme::backgrounds()) {
            QCOMPARE(background.animated, animatedBackgroundIds().contains(background.id));
            QVERIFY(background.animated || builtInBackgroundIds().contains(background.id));
            // animated backgrounds are drawn by the start page: thumbnail only
            QCOMPARE(QImage(theme::backgroundResourcePath(background.id, false)).isNull(), background.animated);
            QVERIFY2(!QImage(theme::backgroundResourcePath(background.id, true)).isNull(), qPrintable(background.id));
        }
        QVERIFY(theme::isAnimatedBackground("anim_grid"));
        QVERIFY(!theme::isAnimatedBackground("dawn"));
        for (const auto &preset : theme::themePresets()) QVERIFY(isValidStartBackground(preset.background));
        QVERIFY(theme::isLightBackground("dawn"));
        QVERIFY(!theme::isLightBackground("aurora"));
        QVERIFY(theme::backgroundResourcePath("../x", false).isEmpty());

        Settings s;
        s.startBackground = "circuit";
        QVERIFY(theme::startBackgroundDataUrl(s).startsWith("data:image/jpeg;base64,"));
        s.startBackground = "none";
        QVERIFY(theme::startBackgroundDataUrl(s).isEmpty());
        QVERIFY(theme::startBackgroundImage(s).isNull());
        s.startBackground = "custom";  // no stored image
        QVERIFY(theme::startBackgroundDataUrl(s).isEmpty());
        s.startBackground = "anim_aurora";
        QVERIFY(theme::startBackgroundDataUrl(s).isEmpty() && theme::hasStartBackground(s));
        s.startBackground = "none";
        QVERIFY(!theme::hasStartBackground(s));
    }

    void appearanceDialogPresetsAndBackgrounds()
    {
        QTemporaryDir dir;
        Settings original;
        QList<Settings> previews;
        AppearanceDialog dialog(original, dir.filePath("bg.jpg"),
                                [&previews](const Settings &s) { previews.append(s); });

        QToolButton *preset = nullptr, *aurora = nullptr;
        for (auto *button : dialog.findChildren<QToolButton *>()) {
            if (button->toolTip() == QStringLiteral("Світанок") && !button->isCheckable()) preset = button;
            if (button->property("backgroundId").toString() == QLatin1String("aurora")) aurora = button;
        }
        QVERIFY(preset && aurora);

        aurora->click();
        QCOMPARE(dialog.result().startBackground, QString("aurora"));
        QCOMPARE(previews.last().startBackground, QString("aurora"));

        preset->click();  // "Світанок": light mode + dawn background in one click
        QCOMPARE(dialog.result().themeMode, QString("light"));
        QCOMPARE(dialog.result().startBackground, QString("dawn"));
        QVERIFY(!dialog.result().accentFromImage);

        for (auto *slider : dialog.findChildren<QSlider *>()) slider->setValue(47);
        QCOMPARE(dialog.result().backgroundDim, 45);  // snaps to 5 % steps

        dialog.reject();
        QCOMPARE(previews.last().startBackground, original.startBackground);
        QCOMPARE(previews.last().themeMode, original.themeMode);
    }

    void appearanceDialogPreviewsAndReverts()
    {
        QTemporaryDir dir;
        Settings original;  // system mode, default accent
        QList<Settings> previews;
        AppearanceDialog dialog(original, dir.filePath("bg.jpg"),
                                [&previews](const Settings &s) { previews.append(s); });

        QRadioButton *darkRadio = nullptr;
        for (auto *radio : dialog.findChildren<QRadioButton *>()) {
            if (radio->text() == QStringLiteral("Темний")) darkRadio = radio;
        }
        QVERIFY(darkRadio);
        darkRadio->click();
        QVERIFY(!previews.isEmpty());
        QCOMPARE(previews.last().themeMode, QString("dark"));
        QCOMPARE(dialog.result().themeMode, QString("dark"));

        // pick the red swatch (tooltip "Червона")
        for (auto *button : dialog.findChildren<QToolButton *>()) {
            if (button->toolTip() == QStringLiteral("Червона")) button->click();
        }
        QCOMPARE(dialog.result().accentColor, QString("#e5484d"));
        QCOMPARE(previews.last().accentColor, QString("#e5484d"));

        dialog.reject();  // cancelling restores the original appearance
        QCOMPARE(previews.last().themeMode, QString("system"));
        QCOMPARE(previews.last().accentColor, original.accentColor);
    }

    void screenshotSaveAndNames()
    {
        QTemporaryDir dir;
        QPixmap image(120, 80);
        image.fill(QColor("#336699"));
        QVERIFY(ScreenshotDialog::save(image, dir.filePath("shots/a.png")));
        QVERIFY(ScreenshotDialog::save(image, dir.filePath("shots/b.jpg")));
        QCOMPARE(QImage(dir.filePath("shots/a.png")).size(), QSize(120, 80));
        QCOMPARE(QImage(dir.filePath("shots/b.jpg")).size(), QSize(120, 80));
        QVERIFY(!ScreenshotDialog::save(QPixmap(), dir.filePath("c.png")));
        QVERIFY(!ScreenshotDialog::save(image, QString()));
        QCOMPARE(ScreenshotDialog::defaultFileName(QDateTime(QDate(2026, 11, 12), QTime(5, 24, 18))),
                 QString("DMU-2026-11-12_05-24-18.png"));
    }
    void regionSelectorCropsDraggedArea()
    {
        QPixmap shot(300, 200);
        shot.fill(Qt::white);
        {
            QPainter painter(&shot);
            painter.fillRect(QRect(50, 40, 100, 60), QColor("#ff0000"));
        }
        RegionSelector selector(shot);
        selector.show();
        QTest::mousePress(&selector, Qt::LeftButton, Qt::NoModifier, QPoint(50, 40));
        QTest::mouseMove(&selector, QPoint(150, 100));
        QTest::mouseRelease(&selector, Qt::LeftButton, Qt::NoModifier, QPoint(150, 100));
        QTest::keyClick(&selector, Qt::Key_Return);
        QCOMPARE(selector.result(), static_cast<int>(QDialog::Accepted));
        QCOMPARE(selector.selection().size(), QSize(100, 60));
        QCOMPARE(selector.selection().toImage().pixelColor(10, 10), QColor("#ff0000"));
    }
    void regionSelectorEscapeAndTinyClicks()
    {
        QPixmap shot(200, 100);
        shot.fill(Qt::white);
        RegionSelector tiny(shot);
        tiny.show();
        QTest::mouseClick(&tiny, Qt::LeftButton, Qt::NoModifier, QPoint(20, 20));
        QTest::keyClick(&tiny, Qt::Key_Return);  // a click is not a selection
        QVERIFY(tiny.selection().isNull());

        RegionSelector cancelled(shot);
        cancelled.show();
        QTest::keyClick(&cancelled, Qt::Key_Escape);
        QCOMPARE(cancelled.result(), static_cast<int>(QDialog::Rejected));
        QVERIFY(cancelled.selection().isNull());
    }

    void tabSearchFiltersAndChooses()
    {
        const QList<TabSearchDialog::Entry> entries{
            {0, "Cambridge Dictionary", QUrl("https://dictionary.cambridge.org/"), false},
            {1, "Вікіпедія — Львів", QUrl("https://uk.wikipedia.org/wiki/Львів"), true},
            {2, "", QUrl("https://example.com/path"), false},
        };
        QVERIFY(TabSearchDialog::matches(entries[0], "cam dict"));
        QVERIFY(!TabSearchDialog::matches(entries[0], "wiki"));
        QVERIFY(TabSearchDialog::matches(entries[1], "львів wikipedia"));
        QVERIFY(TabSearchDialog::matches(entries[2], "EXAMPLE"));

        TabSearchDialog dialog(entries);
        auto *list = dialog.findChild<QListWidget *>();
        auto *input = dialog.findChild<QLineEdit *>();
        QCOMPARE(list->count(), 3);
        QVERIFY(list->item(1)->text().startsWith(QStringLiteral("💤")));  // sleeping tabs are marked

        input->setText("wiki");
        QCOMPARE(list->count(), 1);
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(dialog.chosenIndex(), 1);

        TabSearchDialog cancelled(entries);
        cancelled.reject();
        QCOMPARE(cancelled.chosenIndex(), -1);
    }

    void qrCodecRoundTrip()
    {
        for (const QString &text : {QStringLiteral("https://example.com/a?b=1"), QStringLiteral("Привіт, світе")}) {
            const QImage code = renderQr(text, 300);
            QVERIFY(!code.isNull());
            QImage padded(code.width() + 80, code.height() + 80, QImage::Format_RGB32);
            padded.fill(Qt::white);
            QPainter(&padded).drawImage(40, 40, code);
            const auto decoded = decodeQr(padded);
            QVERIFY(decoded.has_value());
            QCOMPARE(*decoded, text);
        }
        QVERIFY(renderQr(QString(5000, 'x'), 300).isNull());
        QVERIFY(!decodeQr(QImage(200, 200, QImage::Format_RGB32)).has_value());
    }

    void privacyDashboardShowsStats()
    {
        privacy::PrivacyStatsStore stats{QString()};
        stats.recordBlocked("a.com", privacy::BlockKind::Ad);
        stats.recordBlocked("a.com", privacy::BlockKind::Tracker);
        stats.noteThirdParty("a.com", "cdn.x.net");
        stats.recordPage("a.com", false);
        PermissionStore permissions{QString()};
        PrivacyDashboardDialog dialog(&stats, &permissions, QUrl("http://a.com/"));
        auto *table = dialog.findChild<QTableWidget *>();
        QVERIFY(table);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 0)->text(), QString("a.com"));
        QCOMPARE(table->item(0, 2)->text(), QString("2"));
        PrivacyDashboardDialog off(nullptr, nullptr, QUrl());   // private window: no statistics
        QCOMPARE(off.findChild<QTableWidget *>()->rowCount(), 0);
    }

    void permissionsDialogListsAndRevokes()
    {
        PermissionStore store{QString()};
        store.set(QUrl("https://a.example"), "camera", PermissionDecision::Allow);
        store.set(QUrl("https://b.example"), "geolocation", PermissionDecision::Deny);

        PermissionsDialog dialog(&store);
        auto *table = dialog.findChild<QTableWidget *>();
        QCOMPARE(table->rowCount(), 2);
        QCOMPARE(table->item(0, 1)->text(), QString("Камера"));
        QCOMPARE(table->item(0, 2)->text(), QString("Дозволено"));
        QCOMPARE(table->item(1, 2)->text(), QString("Заблоковано"));

        table->selectRow(0);
        for (auto *button : dialog.findChildren<QPushButton *>()) {
            if (button->text() == QStringLiteral("Скасувати вибране")) button->click();
        }
        QCOMPARE(store.entries().size(), qsizetype(1));
        QCOMPARE(table->rowCount(), 1);  // the table follows the store
        QCOMPARE(table->item(0, 0)->text(), QString("https://b.example"));
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    UiTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "test_ui.moc"
