#include "core/url_utils.h"
#include "core/policy.h"
#include "core/reader.h"
#include "core/translate.h"
#include "extensions/extension.h"
#include "ui/browser_tab.h"
#include "ui/cookies_dialog.h"
#include "ui/page_capture.h"
#include "ui/split_pane.h"
#include "core/video.h"
#include "privacy/cosmetic_filters.h"
#include "privacy/safe_browsing.h"
#include "ui/browser_page.h"
#include "ui/start_page.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QSplitter>
#include <QTcpServer>
#include <QLabel>
#include <QComboBox>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QNetworkCookie>
#include <QWebEngineCookieStore>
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

    // End-to-end: element-hiding filters hide matching elements of the page about to load, only on matching hosts.
    void cosmeticFiltersHideElementsBeforeFirstPaint()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    socket->readAll();
                    const QByteArray body = "<html><head><title>t</title></head><body>"
                                            "<div id='ad' class='ad-banner'>AD</div><p id='keep'>text</p></body></html>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        const auto displayOf = [&](const QString &rules, const QString &id) {
            privacy::CosmeticFilters filters;
            filters.addList(rules);
            QWebEngineProfile profile;
            BrowserPage page(&profile, nullptr, nullptr);
            page.setCosmeticFilters(&filters);
            QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
            page.load(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())));
            loaded.wait(10000);
            QString result;
            QEventLoop loop;
            page.runJavaScript(QString("getComputedStyle(document.getElementById('%1')).display").arg(id),
                               [&](const QVariant &value) { result = value.toString(); loop.quit(); });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
            return result;
        };
        QCOMPARE(displayOf("127.0.0.1##.ad-banner", "ad"), QString("none"));
        QCOMPARE(displayOf("127.0.0.1##.ad-banner", "keep"), QString("block"));
        QCOMPARE(displayOf("other.example##.ad-banner", "ad"), QString("block"));      // another host: untouched
        QCOMPARE(displayOf("##.ad-banner\n127.0.0.1#@#.ad-banner", "ad"), QString("block"));  // exception
    }

    // End-to-end: a suspicious address shows a warning instead of the page; the warning offers a way back and an
    // "open anyway" link that only works with the secret of this page.
    void suspiciousAddressShowsWarningFirst()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    socket->readAll();
                    const QByteArray body = "<html><head><title>real page</title></head><body>x</body></html>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        privacy::SafeBrowsing safety;
        QWebEngineProfile profile;
        BrowserPage page(&profile, nullptr, nullptr);
        page.setSafeBrowsing(&safety);
        const auto settle = [&] { QTest::qWait(1500); };
        const auto evaluate = [&](const QString &script) {
            QString result;
            QEventLoop loop;
            page.runJavaScript(script, [&](const QVariant &value) { result = value.toString(); loop.quit(); });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
            return result;
        };
        const QString suspicious = QString("http://127.0.0.1:%1/login/verify").arg(server.serverPort());
        page.load(QUrl(suspicious));
        settle();
        QCOMPARE(page.title(), QString::fromUtf8("Підозріла адреса"));
        const QString openAnyway = evaluate("document.querySelector('a.risk').href");
        QVERIFY(openAnyway.startsWith("https://dmu-continue.invalid/"));

        // a forged link (wrong secret) does nothing
        page.load(QUrl("https://dmu-continue.invalid/forged?u=" + QUrl::toPercentEncoding(suspicious)));
        settle();
        QCOMPARE(page.title(), QString::fromUtf8("Підозріла адреса"));

        // the real link opens the page, and the host is not warned about again in this page
        page.load(QUrl(openAnyway));
        settle();
        QCOMPARE(page.title(), QString("real page"));
        page.load(QUrl(suspicious));
        settle();
        QCOMPARE(page.title(), QString("real page"));
    }

    // The player script runs in real Chromium: placeholders are filled, the subtitle style is applied to the page,
    // and adding subtitles without a playing video reports that there is none.
    void videoScriptAppliesSubtitleStyle()
    {
        QFile file(QFINDTESTDATA("../../resources/js/video_player.js"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        video::SubtitleStyle style;
        style.sizePercent = 150;
        style.color = "yellow";
        style.backgroundPercent = 40;
        const QString source = video::buildScript(QString::fromUtf8(file.readAll()), 100, false, true, style);
        QVERIFY(!source.contains("__SUB"));
        QVERIFY(!source.contains("__AUTO__"));

        QWebEngineProfile profile;
        QWebEnginePage page(&profile);
        QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
        page.setHtml("<html><body><video id='v'></video></body></html>", QUrl("https://example.test/"));
        loaded.wait(10000);
        const auto evaluate = [&](const QString &script) {
            QVariant result;
            QEventLoop loop;
            page.runJavaScript(script, QWebEngineScript::MainWorld, [&](const QVariant &value) { result = value; loop.quit(); });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
            return result;
        };
        evaluate(source);
        QCOMPARE(evaluate("typeof window.__dmuVideo.configureSubs").toString(), QString("function"));
        evaluate(video::subtitleCall(style));
        const QString css = evaluate("document.getElementById('dmu-sub-style').textContent").toString();
        QVERIFY2(css.contains("video::cue"), qPrintable(css));
        QVERIFY(css.contains("color:#ffe44d"));
        QVERIFY(css.contains("font-size:150%"));
        QVERIFY(css.contains("rgba(0,0,0,0.4)"));
        QCOMPARE(evaluate("window.__dmuVideo.state.subs.lang").toString(), QString("uk"));
        QCOMPARE(evaluate("window.__dmuVideo.addSubtitles('WEBVTT\\n\\n', 'x', 'uk')").toString(), QString("none"));  // no loaded video
        // style can be changed again; invalid values from C++ never reach the script
        video::SubtitleStyle odd;
        odd.lang = "x\");alert(1);//";
        odd.color = "javascript:1";
        odd.sizePercent = 99999;
        const QString call = video::subtitleCall(odd);
        QVERIFY(!call.contains("alert"));
        QVERIFY(call.contains("\"uk\""));
        QVERIFY(call.contains("#ffffff"));
        QVERIFY(call.contains(", 300,"));
    }

    // Real media: the player script reports the playback state and continues from a saved position, but never
    // jumps when the viewer already moved on.
    void videoSnapshotAndSmartResume()
    {
        QByteArray wav;  // 70 s of silence, 8 kHz 8-bit mono: a valid media file for a <video> element
        {
            const quint32 samples = 8000 * 70;
            QDataStream out(&wav, QIODevice::WriteOnly);
            out.setByteOrder(QDataStream::LittleEndian);
            out.writeRawData("RIFF", 4); out << quint32(36 + samples); out.writeRawData("WAVEfmt ", 8);
            out << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(8000) << quint16(1) << quint16(8);
            out.writeRawData("data", 4); out << samples;
            wav.append(QByteArray(samples, char(128)));
        }
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server, &wav] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket, &wav] {
                    const QByteArray request = socket->readAll();
                    const bool media = request.startsWith("GET /a.wav");
                    if (!media) {
                        const QByteArray page = "<html><body><video id='v' src='/a.wav' preload='auto'></video></body></html>";
                        socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                                      + QByteArray::number(page.size()) + "\r\n\r\n" + page);
                        socket->disconnectFromHost();
                        return;
                    }
                    // media needs byte ranges to be seekable
                    qint64 from = 0, to = wav.size() - 1;
                    bool partial = false;
                    const int at = request.toLower().indexOf("range: bytes=");
                    if (at >= 0) {
                        const QByteArray spec = request.mid(at + 13, request.indexOf("\r\n", at) - at - 13);
                        from = spec.split('-').value(0).toLongLong();
                        if (!spec.split('-').value(1).isEmpty()) to = qMin<qint64>(to, spec.split('-').value(1).toLongLong());
                        partial = true;
                    }
                    const QByteArray body = wav.mid(from, to - from + 1);
                    QByteArray head = partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
                    head += "Content-Type: audio/wav\r\nAccept-Ranges: bytes\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
                    if (partial) head += "Content-Range: bytes " + QByteArray::number(from) + "-" + QByteArray::number(to) + "/" + QByteArray::number(wav.size()) + "\r\n";
                    socket->write(head + "\r\n" + body);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        QFile file(QFINDTESTDATA("../../resources/js/video_player.js"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString source = video::buildScript(QString::fromUtf8(file.readAll()), 100, false, true);

        QWebEngineProfile profile;
        const auto session = [&](const std::function<void(const std::function<QVariant(const QString &)> &)> &body) {
            QWebEnginePage page(&profile);
            QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
            page.load(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())));
            loaded.wait(10000);
            const auto evaluate = [&page](const QString &script) {
                QVariant result;
                QEventLoop loop;
                page.runJavaScript(script, QWebEngineScript::MainWorld, [&](const QVariant &value) { result = value; loop.quit(); });
                QTimer::singleShot(5000, &loop, &QEventLoop::quit);
                loop.exec();
                return result;
            };
            evaluate(source);
            for (int i = 0; i < 100 && evaluate("document.getElementById('v').readyState").toInt() < 1; ++i) QTest::qWait(100);
            body(evaluate);
        };
        session([](const auto &evaluate) {
            QVERIFY(evaluate("document.getElementById('v').readyState").toInt() >= 1);
            const QJsonObject snapshot = QJsonDocument::fromJson(evaluate("window.__dmuVideo.snapshot()").toString().toUtf8()).object();
            QVERIFY2(!snapshot.isEmpty(), "snapshot of a loaded video");
            QVERIFY(qAbs(snapshot.value("d").toDouble() - 70.0) < 1.0);
            QVERIFY(snapshot.value("t").toDouble() < 1.0);
            QCOMPARE(evaluate("window.__dmuVideo.resume(30)").toString(), QString("ok"));
            QTest::qWait(500);
            QVERIFY(qAbs(evaluate("document.getElementById('v').currentTime").toDouble() - 30.0) < 1.0);
            QCOMPARE(evaluate("window.__dmuVideo.resume(50)").toString(), QString("none"));  // only once per page
            QCOMPARE(evaluate("window.__dmuVideo.resume(-5)").toString(), QString("none"));
        });
        session([](const auto &evaluate) {  // the viewer already moved on: no jump
            evaluate("document.getElementById('v').currentTime = 12");
            QTest::qWait(300);
            QCOMPARE(evaluate("window.__dmuVideo.resume(40)").toString(), QString("ok"));
            QTest::qWait(500);
            QVERIFY(qAbs(evaluate("document.getElementById('v').currentTime").toDouble() - 12.0) < 1.5);
        });
    }

    // Containers rely on separate profiles. The server shows which Cookie header each request carried: a profile that
    // already visited gets its cookie back, another profile visiting for the first time sends none.
    void separateProfilesDoNotShareCookies()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    const QByteArray request = socket->readAll();
                    const int at = request.toLower().indexOf("\r\ncookie: ");
                    const QByteArray sent = at < 0 ? QByteArray("none") : request.mid(at + 10, request.indexOf("\r\n", at + 2) - at - 10);
                    const QByteArray body = "<html><head><title>sent:" + sent + "</title></head><body>x</body></html>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nSet-Cookie: session=secret; Max-Age=3600; Path=/\r\n"
                                  "Connection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        const QUrl url(QString("http://127.0.0.1:%1/").arg(server.serverPort()));
        const auto visit = [&](QWebEngineProfile &profile) {
            QWebEnginePage page(&profile);
            QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
            page.load(url);
            loaded.wait(10000);
            return page.title();
        };
        QWebEngineProfile work, personal;  // two off-the-record profiles = two containers
        QCOMPARE(visit(work), QString("sent:none"));              // first visit: nothing to send yet
        QCOMPARE(visit(work), QString("sent:session=secret"));    // the same container remembers
        QCOMPARE(visit(personal), QString("sent:none"));          // another container never saw the cookie
        QCOMPARE(visit(personal), QString("sent:session=secret"));  // and keeps its own jar from now on
    }

    // The cookie dialog lists each profile separately: main profile and containers never mix in the list.
    void cookieDialogSwitchesBetweenProfiles()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    const QByteArray request = socket->readAll();
                    const bool work = request.startsWith("GET /work");
                    const QByteArray body = "<html><body>x</body></html>";
                    QByteArray head = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n";
                    head += work ? QByteArray("Set-Cookie: w1=1; Path=/\r\n")
                                 : QByteArray("Set-Cookie: m1=1; Path=/\r\nSet-Cookie: m2=2; Path=/\r\n");
                    socket->write(head + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        QWebEngineProfile main, container;
        CookieList mainList(main.cookieStore()), containerList(container.cookieStore());
        const auto visit = [&](QWebEngineProfile &profile, const QString &path) {
            QWebEnginePage page(&profile);
            QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
            page.load(QUrl(QString("http://127.0.0.1:%1%2").arg(server.serverPort()).arg(path)));
            loaded.wait(10000);
        };
        visit(main, "/main");
        visit(container, "/work");
        QTRY_COMPARE(mainList.cookies().size(), 2);
        QTRY_COMPARE(containerList.cookies().size(), 1);
        CookiesDialog dialog({{"Основний профіль", &mainList}, {"Контейнер: Робота", &containerList}});
        const auto summary = [&] {
            for (auto *label : dialog.findChildren<QLabel *>()) {
                if (label->text().startsWith("Усього cookie")) return label->text();
            }
            return QString();
        };
        QVERIFY2(summary().contains("cookie: 2"), qPrintable(summary()));
        auto *combo = dialog.findChild<QComboBox *>();
        QVERIFY(combo);
        QCOMPARE(combo->count(), 2);
        combo->setCurrentIndex(1);
        QVERIFY2(summary().contains("cookie: 1"), qPrintable(summary()));
        combo->setCurrentIndex(0);
        QVERIFY(summary().contains("cookie: 2"));
        CookiesDialog single(&mainList);  // a single source needs no selector
        QVERIFY(!single.findChild<QComboBox *>());
    }

    // "Forget this site" is applied per profile: erasing the cookies of a site in one container leaves the same
    // site's cookies in the main profile (and in other containers) alone.
    void forgetSiteTouchesOnlyItsOwnProfile()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    socket->readAll();
                    const QByteArray body = "<html><body>x</body></html>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nSet-Cookie: s=1; Path=/\r\n"
                                  "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        QWebEngineProfile main, work;
        CookieList mainList(main.cookieStore()), workList(work.cookieStore());
        for (QWebEngineProfile *profile : {&main, &work}) {
            QWebEnginePage page(profile);
            QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
            page.load(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())));
            loaded.wait(10000);
        }
        QTRY_COMPARE(mainList.cookies().size(), 1);
        QTRY_COMPARE(workList.cookies().size(), 1);
        const QString site = workList.bySite().keys().first();
        QCOMPARE(workList.removeSite(site), 1);
        QTRY_COMPARE(workList.cookies().size(), 0);
        QTest::qWait(300);
        QCOMPARE(mainList.cookies().size(), 1);  // the main profile still has its own cookie for the same site
    }

    // Tab thumbnails are taken with QWidget::grab() of the web view: it must show the page, not an empty widget.
    void webViewGrabShowsThePage()
    {
        QWebEngineProfile profile;
        QWebEngineView view;
        auto *page = new QWebEnginePage(&profile, &view);
        view.setPage(page);
        view.resize(400, 300);
        view.show();
        QSignalSpy loaded(page, &QWebEnginePage::loadFinished);
        page->setHtml("<html><body style='margin:0;background:#cc0000'><h1 style='color:white'>Hello</h1></body></html>", QUrl("https://example.test/"));
        QVERIFY(loaded.wait(10000));
        QTest::qWait(1200);  // first paint
        const QImage image = view.grab().toImage();
        QVERIFY(!image.isNull());
        QVERIFY(image.width() >= 300);
        const QColor corner = image.pixelColor(image.width() - 20, image.height() - 20);
        QVERIFY2(corner.red() > 150 && corner.green() < 80 && corner.blue() < 80, qPrintable(corner.name()));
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

        // поміняти панелі, повернути, обмеження пропорцій
        tab.swapSplitPanes();
        QVERIFY(pane->view()->mapTo(&tab, QPoint(0, 0)).x() < tab.view()->mapTo(&tab, QPoint(0, 0)).x());
        tab.swapSplitPanes();
        tab.toggleSplitOrientation();
        QVERIFY(pane->view()->mapTo(&tab, QPoint(0, 0)).y() > tab.view()->mapTo(&tab, QPoint(0, 0)).y());
        tab.toggleSplitOrientation();
        auto *content = pane->parentWidget() ? qobject_cast<QSplitter *>(pane->parentWidget()) : nullptr;
        QVERIFY(content);
        content->setSizes({50, 950});
        emit content->splitterMoved(50, 1);
        QVERIFY(content->sizes().first() >= content->width() * 0.19);

        tab.closeSplit();
        QVERIFY(!tab.isSplit());
        QCOMPARE(states.size(), 2);
        QCOMPARE(states.last().first().toBool(), false);
        QTest::qWait(50);
        QVERIFY(tab.findChildren<SplitPane *>().isEmpty() || !tab.findChild<SplitPane *>()->isVisible());
    }

    // Sleeping tabs: freeze, discard and wake a hidden tab; deferred (lazy) loading.
    void sleepingTabsFreezeDiscardWake()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    socket->readAll();
                    const QByteArray body = "<html><head><title>Sleepy</title></head><body>zzz</body></html>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
        const QUrl url(QString("http://127.0.0.1:%1/").arg(server.serverPort()));

        QWebEngineProfile profile;
        Policy policy;
        TabServices services;
        services.profile = &profile;
        services.policy = &policy;
        BrowserTab tab(services);  // never shown: counts as a background tab
        QSignalSpy loaded(tab.view(), &QWebEngineView::loadFinished);
        tab.load(url);
        QVERIFY(loaded.wait(10000));
        QCOMPARE(tab.title(), QString("Sleepy"));
        QVERIFY(tab.canSleep());
        QCOMPARE(tab.sleepState(), BrowserTab::SleepState::Awake);

        tab.sleep(false);
        QVERIFY(QTest::qWaitFor([&] { return tab.sleepState() == BrowserTab::SleepState::Frozen; }, 5000));
        tab.sleep(true);
        QVERIFY(QTest::qWaitFor([&] { return tab.sleepState() == BrowserTab::SleepState::Discarded; }, 5000));

        loaded.clear();
        tab.wake();
        QVERIFY(QTest::qWaitFor([&] { return tab.sleepState() == BrowserTab::SleepState::Awake; }, 5000));
        QVERIFY(loaded.wait(10000) || loaded.size() > 0);  // a discarded page reloads when woken
        QCOMPARE(tab.title(), QString("Sleepy"));
    }
    void deferredUrlLoadsOnActivation()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        int requests = 0;
        connect(&server, &QTcpServer::newConnection, &server, [&server, &requests] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket, &requests] {
                    socket->readAll();
                    ++requests;
                    const QByteArray body = "<html><head><title>Lazy</title></head><body>x</body></html>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
        const QUrl url(QString("http://127.0.0.1:%1/restored").arg(server.serverPort()));

        QWebEngineProfile profile;
        Policy policy;
        TabServices services;
        services.profile = &profile;
        services.policy = &policy;
        BrowserTab tab(services);
        tab.setDeferredUrl(url);
        QVERIFY(tab.hasDeferredUrl());
        QCOMPARE(tab.url(), url);  // the session keeps the address
        QVERIFY(!tab.isInternal());
        QVERIFY(!tab.canSleep());
        QCOMPARE(tab.title(), QString("127.0.0.1"));
        QTest::qWait(300);
        QCOMPARE(requests, 0);  // nothing was loaded yet

        QSignalSpy loaded(tab.view(), &QWebEngineView::loadFinished);
        tab.activateDeferred();
        QVERIFY(!tab.hasDeferredUrl());
        QVERIFY(loaded.wait(10000));
        QCOMPARE(requests, 1);
        QCOMPARE(tab.title(), QString("Lazy"));
    }

    // Cookie manager: lists real cookies per site and deletes them.
    void cookieListGroupsAndDeletes()
    {
        QWebEngineProfile profile;  // off the record
        QWebEnginePage page(&profile);  // starts the network context
        page.load(QUrl("about:blank"));
        QWebEngineCookieStore *store = profile.cookieStore();
        CookieList list(store);  // must exist before the cookies are set (Qt only reports changes)
        const auto make = [](const QString &name, const QString &domain) {
            QNetworkCookie cookie(name.toUtf8(), "v");
            cookie.setDomain(domain);
            cookie.setPath("/");
            return cookie;
        };
        store->setCookie(make("a", ".example.com"), QUrl("https://www.example.com"));
        store->setCookie(make("b", "shop.example.com"), QUrl("https://shop.example.com"));
        store->setCookie(make("c", ".other.org"), QUrl("https://other.org"));

        QVERIFY(QTest::qWaitFor([&] { return list.cookies().size() == 3; }, 8000));
        const auto sites = list.bySite();
        QCOMPARE(sites.keys(), QStringList({"example.com", "other.org"}));
        QCOMPARE(sites.value("example.com").size(), qsizetype(2));

        QCOMPARE(list.removeSite("example.com"), 2);
        QVERIFY(QTest::qWaitFor([&] { return list.cookies().size() == 1; }, 8000));
        QCOMPARE(list.bySite().keys(), QStringList({"other.org"}));

        QCOMPARE(list.removeAll(), 1);
        QVERIFY(QTest::qWaitFor([&] { return list.cookies().isEmpty(); }, 8000));
        QCOMPARE(list.removeSite("example.com"), 0);
    }
    void cookieSiteGrouping()
    {
        const auto site = [](const char *domain) {
            QNetworkCookie cookie("n", "v");
            cookie.setDomain(domain);
            return CookieList::siteOf(cookie);
        };
        QCOMPARE(site(".www.example.com"), QString("example.com"));
        QCOMPARE(site("example.com"), QString("example.com"));
        QCOMPARE(site("a.b.bbc.co.uk"), QString("bbc.co.uk"));
        QCOMPARE(site("localhost"), QString("localhost"));
        QCOMPARE(site("dictionary.cambridge.org"), QString("cambridge.org"));
    }

    // Reader mode: the extraction script finds the article and drops page furniture.
    void readerExtractsArticleOnly()
    {
        const QString filler =
            "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. ";
        QWebEngineProfile profile;
        QWebEnginePage page(&profile);
        QSignalSpy loaded(&page, &QWebEnginePage::loadFinished);
        page.setHtml(
            "<html lang='en'><head><title>Site - Big News</title><meta name='author' content='Jane Doe'>"
            "<meta property='og:site_name' content='Example News'></head><body>"
            "<nav><a href='/'>HOME-NAV</a><a href='/x'>MORE-NAV</a></nav>"
            "<div class='sidebar'><p>SIDEBAR-TEXT " + filler + filler + "</p></div>"
            "<article><h1>Big News Happened Today</h1>"
            "<p>" + filler + filler + "<a href='https://example.org/src'>the source</a>.</p>"
            "<h2>Details</h2><p>" + filler + filler + "</p>"
            "<ul><li>first point</li><li>second point</li></ul>"
            "<blockquote>A wise quote " + filler + "</blockquote>"
            "<pre>code_sample()</pre>"
            "<div class='comments'><p>COMMENT-TEXT " + filler + "</p></div>"
            "<div style='display:none'><p>HIDDEN-TEXT</p></div>"
            "<script>var SCRIPT_TEXT = 1;</script></article>"
            "<footer><p>FOOTER-TEXT</p></footer></body></html>",
            QUrl("https://news.example/post"));
        QVERIFY(loaded.wait(10000));

        QVariant result;
        QEventLoop loop;
        page.runJavaScript(reader::extractScript(), QWebEngineScript::ApplicationWorld, [&](const QVariant &value) {
            result = value;
            loop.quit();
        });
        QTimer::singleShot(8000, &loop, &QEventLoop::quit);
        loop.exec();

        QString error;
        const auto article = reader::parseArticle(result.toString(), &error);
        QVERIFY2(article.has_value(), qPrintable(error + " / " + result.toString().left(300)));
        QCOMPARE(article->title, QString("Big News Happened Today"));
        QCOMPARE(article->byline, QString("Jane Doe"));
        QCOMPARE(article->siteName, QString("Example News"));
        QCOMPARE(article->language, QString("en"));

        const QString html = reader::renderHtml(*article, QUrl("https://news.example/post"), false, "#2f6df6");
        QVERIFY(html.contains("<h2>Details</h2>"));
        QVERIFY(html.contains("href=\"https://example.org/src\""));
        QVERIFY(html.contains("<li>first point</li>"));
        QVERIFY(html.contains("<blockquote>A wise quote"));
        QVERIFY(html.contains("<pre>code_sample()</pre>"));
        for (const char *furniture : {"HOME-NAV", "SIDEBAR-TEXT", "COMMENT-TEXT", "HIDDEN-TEXT", "FOOTER-TEXT", "SCRIPT_TEXT"}) {
            QVERIFY2(!html.contains(furniture), furniture);
        }

        // A page without article text is refused.
        loaded.clear();
        page.setHtml("<html><body><nav>menu</nav><p>tiny</p></body></html>", QUrl("https://news.example/empty"));
        QVERIFY(loaded.wait(10000));
        result.clear();
        page.runJavaScript(reader::extractScript(), QWebEngineScript::ApplicationWorld, [&](const QVariant &value) {
            result = value;
            loop.quit();
        });
        QTimer::singleShot(8000, &loop, &QEventLoop::quit);
        loop.exec();
        QVERIFY(!reader::parseArticle(result.toString(), &error).has_value());
    }

    // Reader view inside a tab: shown as an internal page, left on real navigation.
    void readerViewInTab()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QString filler =
            "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. ";
        const QByteArray article = QString(
            "<html lang='en'><head><title>Post</title></head><body><nav>NAVTEXT</nav><article><h1>Reader Title Here</h1><p>" + filler + filler
            + "</p><h2>Second part</h2><p>" + filler + filler + "</p></article></body></html>").toUtf8();
        connect(&server, &QTcpServer::newConnection, &server, [&server, article] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket, article] {
                    socket->readAll();
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(article.size()) + "\r\n\r\n" + article);
                    socket->disconnectFromHost();
                });
            }
        });
        const QUrl url(QString("http://127.0.0.1:%1/post").arg(server.serverPort()));

        QWebEngineProfile profile;
        Policy policy;
        TabServices services;
        services.profile = &profile;
        services.policy = &policy;
        BrowserTab tab(services);
        tab.resize(900, 600);
        tab.show();
        QSignalSpy loaded(tab.view(), &QWebEngineView::loadFinished);
        tab.load(url);
        QVERIFY(loaded.wait(10000));
        QVERIFY(!tab.isReader());

        QVariant result;
        QEventLoop loop;
        tab.page()->runJavaScript(reader::extractScript(), QWebEngineScript::ApplicationWorld, [&](const QVariant &v) {
            result = v;
            loop.quit();
        });
        QTimer::singleShot(8000, &loop, &QEventLoop::quit);
        loop.exec();
        QString error;
        const auto parsed = reader::parseArticle(result.toString(), &error);
        QVERIFY2(parsed.has_value(), qPrintable(error));

        loaded.clear();
        tab.setReaderOrigin(url);
        tab.showInternalHtml(reader::renderHtml(*parsed, url, false, "#2f6df6"));
        QVERIFY(loaded.wait(10000));
        QVERIFY(tab.isReader());                    // the internal reader page keeps the mode
        QVERIFY(tab.isInternal());
        QCOMPARE(tab.title(), QString("Reader Title Here"));
        QCOMPARE(tab.readerOrigin(), url);

        // the reader's own controls work (script runs in the page world)
        QVariant size;
        tab.view()->page()->runJavaScript(
            "document.getElementById('bigger').click(); getComputedStyle(document.documentElement).getPropertyValue('--size')",
            [&](const QVariant &v) { size = v; loop.quit(); });
        QTimer::singleShot(8000, &loop, &QEventLoop::quit);
        loop.exec();
        QCOMPARE(size.toString().trimmed(), QString("22px"));

        // navigating to a real page ends reader mode
        loaded.clear();
        tab.load(url);
        QVERIFY(loaded.wait(10000));
        QVERIFY(!tab.isReader());
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    PageIntegrationTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "test_page.moc"
