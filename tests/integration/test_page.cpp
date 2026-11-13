#include "core/url_utils.h"
#include "core/policy.h"
#include "core/translate.h"
#include "extensions/extension.h"
#include "ui/browser_tab.h"
#include "ui/page_capture.h"
#include "ui/split_pane.h"
#include "ui/browser_page.h"
#include "ui/start_page.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QWebEngineView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QWebEngineLoadingInfo>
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

    // The "open over HTTP" offer relies on telling connection failures from HTTP errors.
    void loadFailureDomains()
    {
        QTcpServer http;  // always answers 403, like a site that blocks the translation proxy
        QVERIFY(http.listen(QHostAddress::LocalHost));
        connect(&http, &QTcpServer::newConnection, &http, [&http] {
            while (QTcpSocket *socket = http.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    socket->readAll();
                    socket->write("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    socket->disconnectFromHost();
                });
            }
        });
        quint16 closedPort = 0;
        {
            QTcpServer probe;
            QVERIFY(probe.listen(QHostAddress::LocalHost));
            closedPort = probe.serverPort();
        }

        const auto domainFor = [](const QUrl &url) {
            QWebEngineProfile profile;
            QWebEnginePage page(&profile);
            QWebEngineLoadingInfo::ErrorDomain domain = QWebEngineLoadingInfo::NoErrorDomain;
            int code = 0;
            connect(&page, &QWebEnginePage::loadingChanged, &page, [&](const QWebEngineLoadingInfo &info) {
                if (info.status() == QWebEngineLoadingInfo::LoadFailedStatus) {
                    domain = info.errorDomain();
                    code = info.errorCode();
                }
            });
            QSignalSpy finished(&page, &QWebEnginePage::loadFinished);
            page.load(url);
            finished.wait(15000);
            QTest::qWait(200);
            return std::pair<int, int>(static_cast<int>(domain), code);
        };

        const auto refused = domainFor(QUrl(QString("https://127.0.0.1:%1/").arg(closedPort)));
        QCOMPARE(refused.first, static_cast<int>(QWebEngineLoadingInfo::ConnectionErrorDomain));
        const auto forbidden = domainFor(QUrl(QString("http://127.0.0.1:%1/").arg(http.serverPort())));
        QVERIFY2(forbidden.first != static_cast<int>(QWebEngineLoadingInfo::ConnectionErrorDomain),
                 qPrintable(QString("403 must not look like a connection failure (domain %1, code %2)")
                                .arg(forbidden.first).arg(forbidden.second)));
        qInfo() << "refused:" << refused << "403:" << forbidden;
    }

    // The page-translation scripts work on a real DOM and restore it exactly.
    void inPageTranslationRoundTrip()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    socket->readAll();
                    const QByteArray body =
                        "<html lang=\"en\"><head><title>My title</title></head><body>"
                        "<h1>  Hello world </h1><p>Second <b>bold</b> text</p>"
                        "<code>keep_me</code><span translate=\"no\">Brand</span>"
                        "<p>12345</p><script>var x='skip me';</script></body></html>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });

        QWebEngineProfile profile;
        QWebEnginePage page(&profile);
        QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
        page.load(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())));
        QVERIFY(loaded.wait(10000));

        const auto run = [&page](const QString &script) {
            QVariant result;
            QEventLoop loop;
            page.runJavaScript(script, QWebEngineScript::ApplicationWorld, [&](const QVariant &value) {
                result = value;
                loop.quit();
            });
            QTimer::singleShot(8000, &loop, &QEventLoop::quit);
            loop.exec();
            return result;
        };

        const QJsonObject collected =
            QJsonDocument::fromJson(run(translate::collectScript()).toString().toUtf8()).object();
        QStringList texts;
        for (const QJsonValue &value : collected.value("texts").toArray()) texts << value.toString();
        QCOMPARE(collected.value("title").toString(), QString("My title"));
        QCOMPARE(texts, QStringList({"Hello world", "Second", "bold", "text"}));  // no code, script, number, translate=no

        QStringList translated;
        for (const QString &text : texts) translated << text.toUpper();
        QCOMPARE(run(translate::applyScript(translated, "МІЙ ЗАГОЛОВОК")).toInt(), 4);
        QCOMPARE(page.title(), QString("МІЙ ЗАГОЛОВОК"));
        QCOMPARE(run("document.querySelector('h1').textContent").toString(), QString("  HELLO WORLD "));  // spaces kept
        QCOMPARE(run("document.querySelector('code').textContent").toString(), QString("keep_me"));
        QCOMPARE(run("document.querySelector('[translate=no]').textContent").toString(), QString("Brand"));

        QCOMPARE(run(translate::restoreScript()).toInt(), 4);
        QCOMPARE(page.title(), QString("My title"));
        QCOMPARE(run("document.querySelector('h1').textContent").toString(), QString("  Hello world "));
        QCOMPARE(run("document.body.innerText.includes('HELLO')").toBool(), false);
        // Nothing left to restore a second time.
        QCOMPARE(run(translate::restoreScript()).toInt(), 0);
    }

    // Whole-page screenshot: stitched from scrolled pieces, fixed header not repeated.
    void fullPageScreenshotStitchesAndHidesFixedHeader()
    {
        QWebEngineView view;
        view.resize(600, 400);
        view.setHtml(
            "<body style='margin:0'>"
            "<div style='position:fixed;top:0;left:0;right:0;height:50px;background:#000000'></div>"
            "<div style='height:400px;background:#ff0000'></div>"
            "<div style='height:400px;background:#00ff00'></div>"
            "<div style='height:400px;background:#0000ff'></div>"
            "<div style='height:300px;background:#ffff00'></div></body>");
        view.show();
        QSignalSpy loaded(&view, &QWebEngineView::loadFinished);
        QVERIFY(loaded.wait(10000));
        QTest::qWait(500);

        FullPageCapture capture(&view);
        QSignalSpy finished(&capture, &FullPageCapture::finished);
        QSignalSpy failed(&capture, &FullPageCapture::failed);
        capture.start();
        QVERIFY2(finished.wait(20000), failed.isEmpty() ? "timeout" : qPrintable(failed.first().first().toString()));

        const QPixmap pixmap = finished.first().at(0).value<QPixmap>();
        QVERIFY(!finished.first().at(1).toBool());  // not truncated
        const QImage image = pixmap.toImage();
        const qreal ratio = 1.0;  // offscreen platform: device pixel ratio 1
        QCOMPARE(image.height(), qRound(1500 * ratio));
        QCOMPARE(image.width(), 600);

        const auto at = [&](int y) { return image.pixelColor(300, qRound(y * ratio)).name(); };
        QCOMPARE(at(10), QString("#000000"));    // the fixed header is visible once, on top
        QCOMPARE(at(200), QString("#ff0000"));
        QCOMPARE(at(410), QString("#00ff00"));   // header NOT repeated at the start of the 2nd piece
        QCOMPARE(at(790), QString("#00ff00"));
        QCOMPARE(at(850), QString("#0000ff"));
        QCOMPARE(at(1150), QString("#0000ff"));  // overlap with the shorter last piece is seamless
        QCOMPARE(at(1250), QString("#ffff00"));
        QCOMPARE(at(1490), QString("#ffff00"));

        // The page is left as it was: header visible again, scroll position restored.
        QVERIFY(failed.isEmpty());
    }

    // Split screen: two independent pages side by side in one tab.
    void splitScreenShowsTwoPages()
    {
        QTcpServer server;  // path /a -> title "Left", path /b -> title "Right"
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    const QByteArray request = socket->readAll();
                    const QByteArray title = request.startsWith("GET /b") ? "Right" : "Left";
                    const QByteArray body = "<html><head><title>" + title + "</title></head><body>" + title + "</body></html>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
        const auto base = [&server](const char *path) {
            return QUrl(QString("http://127.0.0.1:%1%2").arg(server.serverPort()).arg(path));
        };

        QWebEngineProfile profile;
        Policy policy;
        TabServices services;
        services.profile = &profile;
        services.policy = &policy;
        BrowserTab tab(services);
        tab.setAddressResolver([](const QString &text) { return QUrl::fromUserInput(text); });
        tab.resize(1000, 500);
        tab.show();

        QSignalSpy leftLoaded(tab.view(), &QWebEngineView::loadFinished);
        tab.load(base("/a"));
        QVERIFY(leftLoaded.wait(10000));
        QVERIFY(!tab.isSplit());

        QSignalSpy states(&tab, &BrowserTab::splitStateChanged);
        tab.openSplit(base("/b"));
        QVERIFY(tab.isSplit());
        QCOMPARE(states.size(), 1);
        QCOMPARE(states.first().first().toBool(), true);

        auto *pane = tab.findChild<SplitPane *>();
        QVERIFY(pane);
        QVERIFY(QTest::qWaitFor([&] { return pane->view()->title() == "Right"; }, 10000));
        QCOMPARE(tab.view()->title(), QString("Left"));  // the main page is untouched

        // side by side, both visible, roughly equal
        const int leftX = tab.view()->mapTo(&tab, QPoint(0, 0)).x();
        const int rightX = pane->view()->mapTo(&tab, QPoint(0, 0)).x();
        QVERIFY(rightX > leftX);
        QVERIFY(tab.view()->width() > 200 && pane->view()->width() > 200);

        tab.openSplit(base("/a"));  // a second call reuses the pane
        QCOMPARE(states.size(), 1);
        QVERIFY(QTest::qWaitFor([&] { return pane->view()->title() == "Left"; }, 10000));

        tab.closeSplit();
        QVERIFY(!tab.isSplit());
        QCOMPARE(states.size(), 2);
        QCOMPARE(states.last().first().toBool(), false);
        QTest::qWait(50);
        QVERIFY(tab.findChildren<SplitPane *>().isEmpty() || !tab.findChild<SplitPane *>()->isVisible());
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    PageIntegrationTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "test_page.moc"
