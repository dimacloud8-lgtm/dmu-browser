#include <QFileInfo>
#include "browser_page.h"

#include "core/url_utils.h"
#include "privacy/site_utils.h"
#include "privacy/stats_store.h"

#include <QDesktopServices>
#include <QMessageBox>
#include <QTimer>

namespace dmu {

namespace {
constexpr int PopupWindowMs = 2000;
constexpr int MaxPopupsPerWindow = 3;

QString blockedPageHtml(const QUrl &url)
{
    return QStringLiteral(
        "<!doctype html><meta charset=utf-8>"
        "<meta http-equiv=Content-Security-Policy content=\"default-src 'none'; style-src 'unsafe-inline'\">"
        "<title>Заблоковано</title><style>"
        "body{font:16px system-ui,sans-serif;max-width:560px;margin:15vh auto;padding:0 20px;color:#222;background:#fff}"
        "@media(prefers-color-scheme:dark){body{color:#eee;background:#1c1c1e}}"
        "h1{font-size:22px}code{word-break:break-all}</style>"
        "<h1>Доступ заблоковано політикою організації</h1>"
        "<p>Адміністратор обмежив перехід на цю адресу:</p><p><code>%1</code></p>")
        .arg(url.toDisplayString().toHtmlEscaped());
}
} // namespace

BrowserPage::BrowserPage(QWebEngineProfile *profile, const Policy *policy, QObject *parent)
    : QWebEnginePage(profile, parent), policy_(policy)
{
    popupWindow_.start();
}

static QString &offlineDirectory()
{
    static QString path;
    return path;
}

void BrowserPage::setOfflineDirectory(const QString &path)
{
    offlineDirectory() = path.isEmpty() ? QString() : QFileInfo(path).canonicalFilePath();
}

bool BrowserPage::isOfflineCopy(const QUrl &url)
{
    if (!url.isLocalFile() || offlineDirectory().isEmpty()) return false;
    const QFileInfo info(url.toLocalFile());
    return info.isFile() && info.suffix() == QLatin1String("mhtml") && info.canonicalPath() == offlineDirectory();
}

void BrowserPage::setStatsStore(privacy::PrivacyStatsStore *store)
{
    stats_ = store;
    if (!store) return;
    connect(this, &QWebEnginePage::loadFinished, this, [this](bool ok) {
        const QUrl current = url();
        if (!ok || !stats_ || (current.scheme() != QLatin1String("http") && current.scheme() != QLatin1String("https"))) return;
        stats_->recordPage(privacy::siteOf(current.host(QUrl::EncodeUnicode)), current.scheme() == QLatin1String("https"));
    });
}

void BrowserPage::javaScriptConsoleMessage(JavaScriptConsoleMessageLevel level, const QString &message, int lineNumber,
                                           const QString &sourceId)
{
    if (message.startsWith(QLatin1String("dmu-fp:"))) {
        if (stats_) stats_->recordFingerprint(privacy::siteOf(url().host(QUrl::EncodeUnicode)));
        return; // the shield's own marker, not page output
    }
    QWebEnginePage::javaScriptConsoleMessage(level, message, lineNumber, sourceId);
}

void BrowserPage::showInternalHtml(const QString &html)
{
    loadingInternal_ = true;
    setHtml(html, QUrl(QStringLiteral("about:blank")));
}

bool BrowserPage::allowPopup()
{
    if (popupWindow_.elapsed() > PopupWindowMs) {
        popupWindow_.restart();
        popupCount_ = 0;
    }
    return ++popupCount_ <= MaxPopupsPerWindow;
}

QWebEnginePage *BrowserPage::createWindow(WebWindowType type)
{
    if (!windowFactory_ || !allowPopup()) return nullptr;
    return windowFactory_(type);
}

bool BrowserPage::acceptNavigationRequest(const QUrl &url, NavigationType type,
                                          bool isMainFrame)
{
    Q_UNUSED(type)
    if (!isMainFrame) return true;

    if (loadingInternal_ && url.scheme() == QLatin1String("data")) {
        loadingInternal_ = false;
        return true;
    }
    if (url::isExternalScheme(url)) {
        const auto answer = QMessageBox::question(
            nullptr, QStringLiteral("Зовнішня програма"),
            QStringLiteral("Відкрити зовнішнє посилання?\n%1").arg(url.toDisplayString()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes) QDesktopServices::openUrl(url);
        return false;
    }
    if (isOfflineCopy(url)) return true;
    if (!url::isMainFrameSchemeAllowed(url)) {
        emit navigationBlocked(url);
        return false;
    }
    if (policy_ && !isNavigationAllowed(*policy_, url)) {
        emit navigationBlocked(url);
        QTimer::singleShot(0, this, [this, url] { showInternalHtml(blockedPageHtml(url)); });
        return false;
    }
    return true;
}

} // namespace dmu
