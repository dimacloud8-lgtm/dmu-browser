#include "data/url_record_store.h"
#include "net/download_manager.h"
#include "ui/library_dialog.h"
#include "ui/appearance_dialog.h"
#include "ui/background_editor_dialog.h"
#include "ui/background_preview.h"
#include "ui/reading_center.h"
#include "ui/tab_preview.h"
#include "ui/tab_widget.h"
#include "ui/subscriptions_dialog.h"
#include "ui/window_geometry.h"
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
#include <QComboBox>
#include <QLabel>
#include <QScreen>
#include <QDialogButtonBox>
#include <QScrollBar>
#include <QScrollArea>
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

    void backgroundLibraryAnimatedAndEditing()
    {
        QTemporaryDir dir;
        const QString library = dir.filePath("theme/library");

        // animated GIF is stored unchanged and recognised as animated
        const QByteArray gif = QByteArray::fromBase64("R0lGODlhCAAIAIEAAP8AAAAAAAAAAAAAACH/C05FVFNDQVBFMi4wAwEAAAAh+QQACgAAACwAAAAACAAIAAAIDwABCBxIsKDBgwgTKkwYEAAh+QQBCgABACwAAAAACAAIAIEAAP8AAAAAAAAAAAAIDwABCBxIsKDBgwgTKkwYEAA7");
        QFile gifFile(dir.filePath("anim.gif"));
        QVERIFY(gifFile.open(QIODevice::WriteOnly));
        gifFile.write(gif);
        gifFile.close();
        QString saved, notice, error;
        QVERIFY2(theme::importToLibrary(gifFile.fileName(), library, &saved, &notice, &error), qPrintable(error));
        QVERIFY(saved.endsWith(".gif"));
        QVERIFY(theme::isAnimatedImageFile(saved));
        QVERIFY(theme::backgroundDataUrl(saved).startsWith("data:image/gif;base64,"));
        QFile storedGif(saved);
        QVERIFY(storedGif.open(QIODevice::ReadOnly));
        QCOMPARE(storedGif.readAll(), gif);
        storedGif.close();

        // animated WebP is recognised by content
        const QByteArray webp = QByteArray::fromBase64("UklGRsQAAABXRUJQVlA4WAoAAAACAAAABwAABwAAQU5JTQYAAAAAAAAAAABBTk1GSgAAAAAAAAAAAAcAAAcAAGQAAAJWUDggMgAAADABAJ0BKggACAABQCYloAADcAD+8ut///mwP/bz/wR6Af//0uD//pcH//S4P/SkAAAAQU5NRkYAAAAAAAAAAAAHAAAHAABkAAAAVlA4IC4AAAA0AQCdASoIAAgAAAAmJaAAA3AA/vtV4///S4P/+lwf/9Lg/9Lg//rV5Vesq6AA");
        QCOMPARE(theme::imageMimeType(webp), QString("image/webp"));
        QVERIFY(theme::isAnimatedImageBytes(webp));

        // a still PNG becomes a JPEG that fits the limits
        QImage still(3000, 2000, QImage::Format_RGB32);
        still.fill(QColor("#cc5500"));
        QVERIFY(still.save(dir.filePath("still.png")));
        QString stillPath;
        QTest::qWait(5);  // file names carry a millisecond timestamp
        QVERIFY2(theme::importToLibrary(dir.filePath("still.png"), library, &stillPath, &notice, &error), qPrintable(error));
        QVERIFY(stillPath.endsWith(".jpg"));
        QVERIFY(!theme::isAnimatedImageFile(stillPath));
        QVERIFY(QImage(stillPath).width() <= 1920);
        QCOMPARE(theme::libraryImages(library).size(), 2);
        QCOMPARE(theme::libraryImages(library).first(), stillPath);  // newest first

        // junk and files outside the library are refused
        QFile junk(dir.filePath("junk.gif"));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write("GIF89a-not-really-an-image");
        junk.close();
        QVERIFY(!theme::importToLibrary(junk.fileName(), library, &saved, &notice, &error));
        QVERIFY(theme::backgroundDataUrl(junk.fileName()).isEmpty());
        QVERIFY(!theme::removeFromLibrary(library, dir.filePath("still.png")));
        QVERIFY(QFile::exists(dir.filePath("still.png")));
        QVERIFY(theme::removeFromLibrary(library, stillPath));
        QCOMPARE(theme::libraryImages(library).size(), 1);

        // an edited picture is stored as a new JPEG item
        QString editedPath;
        QVERIFY(theme::saveEditedImage(QImage(80, 80, QImage::Format_RGB32), library, &editedPath));
        QVERIFY(editedPath.endsWith(".jpg"));
    }

    void backgroundDataUrlIsCachedAndFollowsTheFile()
    {
        QTemporaryDir dir;
        QImage red(200, 120, QImage::Format_RGB32), blue(200, 120, QImage::Format_RGB32);
        red.fill(Qt::red);
        blue.fill(Qt::blue);
        const QString path = dir.filePath("bg.png");
        QVERIFY(red.save(path));
        const QString first = theme::backgroundDataUrl(path);
        QVERIFY(first.startsWith("data:image/png;base64,"));
        QCOMPARE(theme::backgroundDataUrl(path), first);  // served from the cache
        QTest::qWait(1100);  // modification time has a resolution of up to a second on some file systems
        QVERIFY(blue.save(path));
        const QString second = theme::backgroundDataUrl(path);
        QVERIFY(second != first);  // a changed file is read again
        QVERIFY(QFile::remove(path));
        QVERIFY(theme::backgroundDataUrl(path).isEmpty());  // a missing file is not served from the cache
    }

    void themeSurvivesPlatformPaletteReset()
    {
        Settings dark;
        dark.themeMode = "dark";
        theme::apply(dark);
        const QColor wantedWindow = QApplication::palette().color(QPalette::Window);
        QApplication::setPalette(QPalette(QColor("#ffffff")));  // what a platform theme change does
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::palette().color(QPalette::Window), wantedWindow);

        Settings light;
        light.themeMode = "light";
        theme::apply(light);
        QVERIFY(QApplication::palette().color(QPalette::Window) != wantedWindow);  // an explicit change still wins
        theme::apply(dark);
        QCOMPARE(QApplication::palette().color(QPalette::Window), wantedWindow);
    }

    void initialWindowFitsTheScreen()
    {
        const QRect laptop(0, 0, 1280, 680);  // 1920x1080 at 150 % scaling minus the taskbar
        const QRect r = initialWindowRect(laptop);
        QVERIFY(laptop.contains(r));
        QVERIFY(r.width() <= 1152 && r.height() <= 612);
        QCOMPARE(r.center(), laptop.center());
        const QRect big(0, 0, 3840, 2100);
        QCOMPARE(initialWindowRect(big).size(), QSize(1440, 900));  // large screens keep the usual size
        const QRect tiny(100, 50, 500, 300);  // below the minimum: still inside the screen
        QVERIFY(tiny.contains(initialWindowRect(tiny)));
        const QRect secondScreen(1920, 0, 1366, 728);
        QVERIFY(secondScreen.contains(initialWindowRect(secondScreen)));
    }

    void appearanceDialogFitsSmallScreensAndScrolls()
    {
        QTemporaryDir dir;
        Settings s;
        AppearanceDialog dialog(s, dir.filePath("theme/background.jpg"), [](const Settings &) {});
        const QRect area = QGuiApplication::primaryScreen()->availableGeometry();
        QVERIFY(dialog.height() <= area.height() * 85 / 100);
        QVERIFY(dialog.width() <= area.width());
        QVERIFY(dialog.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
        QVERIFY(dialog.windowFlags().testFlag(Qt::WindowMinimizeButtonHint));
        QVERIFY(dialog.isSizeGripEnabled());
        QVERIFY(dialog.minimumHeight() <= 300);  // can be made small, the content scrolls
        auto *scroll = dialog.findChild<QScrollArea *>();
        QVERIFY(scroll);
        QVERIFY(scroll->widgetResizable());
        // buttons are outside the scrolled area
        auto *buttons = dialog.findChild<QDialogButtonBox *>();
        QVERIFY(buttons);
        QVERIFY(!scroll->widget()->isAncestorOf(buttons));
        dialog.resize(430, 320);
        dialog.show();
        QCoreApplication::processEvents();
        QVERIFY(scroll->verticalScrollBar()->maximum() > 0);  // content taller than the window: scrollable
    }

    void appearanceDialogLivePreviewMovesAndZoomsThePicture()
    {
        QTemporaryDir dir;
        QImage image(640, 400, QImage::Format_RGB32);
        image.fill(QColor("#3366cc"));
        QVERIFY(image.save(dir.filePath("own.png")));
        QString saved, notice, error;
        QVERIFY(theme::importToLibrary(dir.filePath("own.png"), dir.filePath("theme/library"), &saved, &notice, &error));
        Settings original;
        original.startBackground = "none";
        QList<Settings> previews;
        AppearanceDialog dialog(original, dir.filePath("theme/background.jpg"), [&previews](const Settings &s) { previews.append(s); });
        BackgroundPreview *live = nullptr;  // not a Q_OBJECT: qobject_cast would match any widget
        for (auto *widget : dialog.findChildren<QWidget *>()) {
            if (auto *candidate = dynamic_cast<BackgroundPreview *>(widget)) live = candidate;
        }
        QVERIFY(live);
        dialog.show();
        QCoreApplication::processEvents();
        QVERIFY(!live->isVisible());  // nothing to place without a picture
        for (auto *button : dialog.findChildren<QToolButton *>()) {
            if (button->property("libraryPath").toString() == saved) button->click();
        }
        QCoreApplication::processEvents();
        QVERIFY(live->isVisible());
        live->onPan(10, 90);  // what dragging the picture does
        QCOMPARE(dialog.result().backgroundPosX, 10);
        QCOMPARE(dialog.result().backgroundPosY, 90);
        QCOMPARE(previews.last().backgroundPosX, 10);  // the start page behind follows
        live->onZoom(180);
        QCOMPARE(dialog.result().backgroundZoom, 180);
        for (auto *button : dialog.findChildren<QPushButton *>()) {
            if (button->text() == QStringLiteral("Скинути положення")) button->click();
        }
        QCOMPARE(dialog.result().backgroundZoom, 100);
        QCOMPARE(dialog.result().backgroundPosX, 50);
        if (qEnvironmentVariableIsSet("DMU_SHOT")) dialog.grab().save(qEnvironmentVariable("DMU_SHOT"));
    }

    void readingCenterEmitsRequestsAndShowsState()
    {
        ReadingCenter center;
        QVERIFY(!center.isVisible());  // hidden until the user opens it
        QSignalSpy read(&center, &ReadingCenter::readRequested), listen(&center, &ReadingCenter::listenRequested),
            summary(&center, &ReadingCenter::summaryRequested), offline(&center, &ReadingCenter::offlineRequested),
            close(&center, &ReadingCenter::closeRequested);
        const auto click = [&](const QString &text) {
            for (auto *button : center.findChildren<QToolButton *>()) {
                if (button->text().contains(text) && button->isEnabled()) { button->click(); return true; }
            }
            return false;
        };
        QVERIFY(click("Читати"));
        QVERIFY(click("Слухати"));
        QVERIFY(click("Підсумок"));
        QVERIFY(click("Зберегти офлайн"));
        QVERIFY(click("✕"));
        QCOMPARE(read.count(), 1);
        QCOMPARE(listen.count(), 1);
        QCOMPARE(summary.count(), 1);
        QCOMPARE(offline.count(), 1);
        QCOMPARE(close.count(), 1);
        center.setReaderActive(true);
        QVERIFY(click("Вийти з читання"));
        QCOMPARE(read.count(), 2);
        center.setOfflineSaved(true);
        QVERIFY(click("Збережено офлайн"));
        center.setListenAvailable(false);
        QVERIFY(!click("Слухати"));  // disabled without a synthesizer
        center.setAiAvailable(false);
        QVERIFY(!click("Підсумок"));
        QCOMPARE(listen.count(), 1);
        QCOMPARE(summary.count(), 1);
        center.setInfo("≈ 100 слів");
        QVERIFY(center.findChildren<QLabel *>().last()->text().contains("100"));
    }

    void subscriptionsDialogTogglesAndWorksOnACopy()
    {
        privacy::SubscriptionStore original;
        SubscriptionsDialog dialog(original, nullptr);
        auto *list = dialog.findChild<QListWidget *>();
        QVERIFY(list);
        QCOMPARE(list->count(), 3);
        for (int i = 0; i < list->count(); ++i) QCOMPARE(list->item(i)->checkState(), Qt::Unchecked);  // nothing on by default
        QListWidgetItem *urlhaus = nullptr;
        for (int i = 0; i < list->count(); ++i) {
            if (list->item(i)->data(Qt::UserRole).toString() == "urlhaus") urlhaus = list->item(i);
        }
        QVERIFY(urlhaus);
        urlhaus->setCheckState(Qt::Checked);
        QVERIFY(dialog.result().find("urlhaus")->enabled);
        QVERIFY(!original.find("urlhaus")->enabled);            // the window's store changes only on OK
        for (auto *combo : dialog.findChildren<QComboBox *>()) combo->setCurrentIndex(combo->findData(168));
        QCOMPARE(dialog.result().intervalHours(), 168);
        QVERIFY(!dialog.updateNowRequested());
        for (auto *button : dialog.findChildren<QPushButton *>()) {
            if (button->text() == QStringLiteral("Оновити зараз")) button->click();
        }
        QVERIFY(dialog.updateNowRequested());
    }

    void tabPreviewPositionStaysOnScreen()
    {
        const QRect screen(0, 0, 1920, 1080);
        const QSize card(300, 240);
        // under the middle of the tab
        QCOMPARE(previewPosition(QRect(500, 10, 160, 30), card, screen), QPoint(429, 45));  // QRect::center() and bottom() are inclusive
        // near the left and right edges: shifted inside
        QCOMPARE(previewPosition(QRect(0, 10, 160, 30), card, screen).x(), 0);
        QCOMPARE(previewPosition(QRect(1800, 10, 160, 30), card, screen).x(), 1920 - 300);
        // a tab bar at the bottom of the screen: the card goes above the tab
        const QPoint above = previewPosition(QRect(500, 1040, 160, 30), card, screen);
        QVERIFY(above.y() + card.height() <= 1040);
        QVERIFY(above.y() >= 0);
        // a card larger than the screen cannot leave it on the top-left side
        const QPoint huge = previewPosition(QRect(10, 10, 100, 30), QSize(3000, 2000), screen);
        QVERIFY(huge.x() >= 0 && huge.y() >= 0);
        // a second screen at an offset
        const QRect second(1920, 0, 1366, 768);
        const QPoint p = previewPosition(QRect(3200, 10, 160, 30), card, second);
        QVERIFY(second.contains(p) && p.x() + card.width() <= second.right() + 1);
    }

    void tabPreviewShowsThumbnailAndText()
    {
        TabPreview preview;
        QVERIFY(!preview.isVisible());
        QPixmap thumb(560, 350);
        thumb.fill(Qt::darkGreen);
        preview.showFor(QRect(100, 20, 150, 28), thumb, "A page title", "https://example.com/path");
        QVERIFY(preview.isVisible());
        const auto labels = preview.findChildren<QLabel *>();
        QStringList texts;
        QSize imageSize;
        for (auto *label : labels) {
            if (!label->text().isEmpty()) texts << label->text();
            if (!label->pixmap().isNull()) imageSize = label->pixmap().size();
        }
        QVERIFY(texts.contains("A page title"));
        QVERIFY(texts.contains("https://example.com/path"));
        QVERIFY(imageSize.width() <= TabPreview::ThumbnailWidth && imageSize.height() <= TabPreview::ThumbnailHeight);
        QCOMPARE(imageSize.width() * 350, imageSize.height() * 560);  // aspect ratio kept (560:350)
        // a tab that has not been seen yet: text only, and without a title the address stands in
        preview.showFor(QRect(100, 20, 150, 28), QPixmap(), QString(), "https://example.org/");
        for (auto *label : preview.findChildren<QLabel *>()) {
            if (label->size() == QSize(TabPreview::ThumbnailWidth, TabPreview::ThumbnailHeight)) QVERIFY(!label->isVisible());
        }
        preview.dismiss();
        QVERIFY(!preview.isVisible());
    }

    void tabBarReportsHoveredTab()
    {
        TabBar bar;
        bar.addTab("one");
        bar.addTab("two");
        bar.resize(400, 30);
        bar.show();
        QSignalSpy hovered(&bar, &TabBar::hoverChanged);
        const auto move = [&bar](const QPoint &p) {
            QMouseEvent event(QEvent::MouseMove, QPointF(p), bar.mapToGlobal(QPointF(p)), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&bar, &event);
        };
        move(bar.tabRect(0).center());
        move(bar.tabRect(0).center() + QPoint(2, 0));  // still the same tab: no new signal
        move(bar.tabRect(1).center());
        QCoreApplication::sendEvent(&bar, new QEvent(QEvent::Leave));
        QCOMPARE(hovered.count(), 3);
        QCOMPARE(hovered.at(0).at(0).toInt(), 0);
        QCOMPARE(hovered.at(1).at(0).toInt(), 1);
        QCOMPARE(hovered.at(2).at(0).toInt(), -1);
    }

    void renderBackgroundFollowsCssRules()
    {
        QImage source(400, 200, QImage::Format_RGB32);
        source.fill(Qt::black);
        {
            QPainter painter(&source);
            painter.fillRect(0, 0, 200, 200, QColor("#ff0000"));    // left half red
            painter.fillRect(200, 0, 200, 200, QColor("#0000ff"));  // right half blue
        }
        const QSize target(100, 100);
        // cover, focal point left: only red is visible; right: only blue
        QCOMPARE(theme::renderBackground(source, target, "cover", 100, 0, 50).pixelColor(50, 50), QColor("#ff0000"));
        QCOMPARE(theme::renderBackground(source, target, "cover", 100, 100, 50).pixelColor(50, 50), QColor("#0000ff"));
        // contain: letterbox above and below stays the neutral canvas colour
        const QImage contain = theme::renderBackground(source, target, "contain", 100, 50, 50);
        QCOMPARE(contain.pixelColor(25, 50), QColor("#ff0000"));
        QCOMPARE(contain.pixelColor(50, 5), QColor("#202124"));
        // zoom 200 % around the left edge enlarges red further
        QCOMPARE(theme::renderBackground(source, target, "cover", 200, 0, 50).pixelColor(90, 50), QColor("#ff0000"));
        // stretch fills everything; a null source gives the neutral canvas
        QCOMPARE(theme::renderBackground(source, target, "stretch", 100, 50, 50).pixelColor(5, 5), QColor("#ff0000"));
        QCOMPARE(theme::renderBackground(QImage(), target, "cover", 100, 50, 50).pixelColor(1, 1), QColor("#202124"));
    }

    void appearanceDialogLibraryAndEditor()
    {
        QTemporaryDir dir;
        QImage image(640, 400, QImage::Format_RGB32);
        image.fill(QColor("#3366cc"));
        QVERIFY(image.save(dir.filePath("own.png")));
        QString saved, notice, error;
        QVERIFY(theme::importToLibrary(dir.filePath("own.png"), dir.filePath("theme/library"), &saved, &notice, &error));

        Settings original;
        QList<Settings> previews;
        AppearanceDialog dialog(original, dir.filePath("theme/background.jpg"),
                                [&previews](const Settings &s) { previews.append(s); });
        QToolButton *tile = nullptr;
        for (auto *button : dialog.findChildren<QToolButton *>()) {
            if (button->property("libraryPath").toString() == saved) tile = button;
        }
        QVERIFY(tile);
        tile->click();
        QCOMPARE(dialog.result().startBackground, QString("custom"));
        QCOMPARE(dialog.result().backgroundImage, saved);
        QCOMPARE(previews.last().backgroundImage, saved);

        BackgroundEditorDialog editor(dialog.result(), dir.filePath("theme/library"));
        for (auto *combo : editor.findChildren<QComboBox *>()) combo->setCurrentIndex(1);  // contain
        QCOMPARE(editor.result().backgroundFit, QString("contain"));
        for (auto *slider : editor.findChildren<QSlider *>()) slider->setValue(slider->maximum());
        QCOMPARE(editor.result().backgroundZoom, 300);
        QCOMPARE(editor.result().backgroundBlur, 20);
        for (auto *button : editor.findChildren<QPushButton *>()) {
            if (button->text() == QStringLiteral("Скинути")) button->click();
        }
        QCOMPARE(editor.result().backgroundZoom, 100);
        QCOMPARE(editor.result().backgroundFit, QString("cover"));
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
