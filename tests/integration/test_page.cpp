#include "core/url_utils.h"
#include "core/translate.h"
#include "extensions/extension.h"
#include "ui/browser_page.h"
#include "ui/start_page.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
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

    // End-to-end: an extension script is injected only into matching pages.
    void extensionScriptRunsOnMatchingPagesOnly()
    {
        QTcpServer server;  // answers every request with a tiny HTML page
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    socket->readAll();
                    const QByteArray body = "<html><head><title>orig</title></head><body>x</body></html>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });

        QTemporaryDir dir;
        QFile script(dir.filePath("a.js"));
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("document.title = 'injected'; document.body.style.background = 'red';");
        script.close();

        const auto titleFor = [&](const QString &pattern) {
            Extension extension;
            extension.id = "e2e";
            extension.name = "E2E";
            extension.directory = dir.path();
            ContentScript content;
            content.matches = {pattern};
            content.js = {"a.js"};
            content.runAt = "document_end";
            extension.scripts << content;

            QWebEngineProfile profile;
            for (const InjectableScript &item : extensions::buildScripts(extension, nullptr)) {
                QWebEngineScript web;
                web.setName(item.name);
                web.setSourceCode(item.source);
                web.setInjectionPoint(QWebEngineScript::DocumentReady);
                web.setWorldId(QWebEngineScript::ApplicationWorld);
                profile.scripts()->insert(web);
            }
            QWebEnginePage page(&profile);
            QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
            page.load(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())));
            loaded.wait(10000);
            QTest::qWait(300);
            return page.title();
        };

        QCOMPARE(titleFor(QString("http://127.0.0.1/*")), QString("injected"));
        QCOMPARE(titleFor(QString("https://other.example/*")), QString("orig"));
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    PageIntegrationTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "test_page.moc"
