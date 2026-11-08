#include "core/url_utils.h"
#include "ui/browser_page.h"
#include "ui/start_page.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QWebEngineProfile>
#include <QTest>

using namespace dmu;

// Requires a Chromium-capable environment (CI sets QTWEBENGINE_CHROMIUM_FLAGS
// as needed, e.g. --no-sandbox in containers).
class PageIntegrationTests : public QObject
{
    Q_OBJECT

    static QString plainText(BrowserPage &page)
    {
        QString text;
        bool done = false;
        page.toPlainText([&](const QString &value) { text = value; done = true; });
        QElapsedTimer timer;
        timer.start();
        while (!done && timer.elapsed() < 5000) QTest::qWait(50);
        return text;
    }

private slots:
    void startPageRenders()
    {
        QWebEngineProfile profile;
        Policy policy;
        BrowserPage page(&profile, &policy, nullptr);
        QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
        StartPageModel model;
        model.searchTemplate = dmu::url::DefaultSearchTemplate;
        model.shortcuts.append({"Example", QUrl("https://example.com")});
        page.showInternalHtml(buildStartPageHtml(model));
        QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, 10000);
        QVERIFY(loaded.first().first().toBool());
        QVERIFY(plainText(page).contains("Example"));
    }

    void dangerousSchemesAreBlocked()
    {
        QWebEngineProfile profile;
        Policy policy;
        BrowserPage page(&profile, &policy, nullptr);
        QSignalSpy blocked(&page, &BrowserPage::navigationBlocked);
        page.setUrl(QUrl("file:///etc/passwd"));
        QTRY_COMPARE_WITH_TIMEOUT(blocked.count(), 1, 5000);
    }

    void policyBlocksDomainWithExplanationPage()
    {
        QWebEngineProfile profile;
        Policy policy;
        policy.blockedDomains.insert("blocked.test");
        BrowserPage page(&profile, &policy, nullptr);
        QSignalSpy blocked(&page, &BrowserPage::navigationBlocked);
        QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
        page.setUrl(QUrl("https://www.blocked.test/"));
        QTRY_COMPARE_WITH_TIMEOUT(blocked.count(), 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(loaded.count() >= 1, 10000);
        QVERIFY(plainText(page).contains("політик"));
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    PageIntegrationTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "test_page.moc"
