#include <QFileInfo>
#include "browser_page.h"

#include "core/url_utils.h"
#include "core/webapp.h"
#include "privacy/cosmetic_filters.h"
#include "privacy/safe_browsing.h"
#include "privacy/site_utils.h"
#include "privacy/stats_store.h"

#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QWebEngineHistory>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QMessageBox>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>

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

// Interstitial for a dangerous or suspicious address. Both buttons are plain links to a private address that the page
// object recognises (with a secret nonce), so no script is needed.
QString warningPageHtml(const QUrl &url, const privacy::SafetyVerdict &verdict, const QString &nonce)
{
    const bool malicious = verdict.level == privacy::SafetyVerdict::Level::Malicious;
    const QString base = QStringLiteral("https://dmu-continue.invalid/%1").arg(nonce);
    QUrlQuery open;
    open.addQueryItem(QStringLiteral("u"), QString::fromLatin1(url.toEncoded().toPercentEncoding()));
    return QStringLiteral(
        "<!doctype html><meta charset=utf-8>"
        "<meta http-equiv=Content-Security-Policy content=\"default-src 'none'; style-src 'unsafe-inline'\">"
        "<title>%1</title><style>"
        "body{font:16px system-ui,sans-serif;max-width:600px;margin:12vh auto;padding:0 20px;color:#222;background:#fff}"
        "@media(prefers-color-scheme:dark){body{color:#eee;background:#1c1c1e}}"
        "h1{font-size:24px;color:%2}code{word-break:break-all}"
        "a.safe{display:inline-block;margin:12px 12px 0 0;padding:10px 18px;border-radius:8px;background:#2563eb;color:#fff;text-decoration:none}"
        "a.risk{font-size:13px;color:#888}</style>"
        "<h1>%1</h1><p>%3</p><p><code>%4</code></p>"
        "<a class=safe href=\"%5?back=1\">Повернутися назад</a><br>"
        "<a class=risk href=\"%5?%6\">Я розумію ризик, відкрити сторінку</a>")
        .arg(malicious ? QStringLiteral("Небезпечний сайт") : QStringLiteral("Підозріла адреса"),
             malicious ? QStringLiteral("#dc2626") : QStringLiteral("#d97706"),
             verdict.reason.toHtmlEscaped(), url.toDisplayString().toHtmlEscaped(), base, open.toString());
}
} // namespace

BrowserPage::BrowserPage(QWebEngineProfile *profile, const Policy *policy, QObject *parent)
    : QWebEnginePage(profile, parent), policy_(policy)
{
    popupWindow_.start();
    safetyNonce_ = QUuid::createUuid().toString(QUuid::Id128);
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
    if (!isMainFrame) return true;
    if (appUrl_.isValid() && type == NavigationTypeLinkClicked && webapp::isInstallable(url) && !webapp::sameSite(url, appUrl_)) {
        QDesktopServices::openUrl(url);  // another site: not inside the application
        return false;
    }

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
    if (navigationHook_ && navigationHook_(url, type)) return false;
    if (handleSafety(url)) return false;
    applyCosmetic(url);
    return true;
}

bool BrowserPage::handleSafety(const QUrl &url)
{
    if (url.host() == QLatin1String("dmu-continue.invalid")) {  // answer of the warning page
        if (url.path() != QLatin1Char('/') + safetyNonce_) return true;  // forged: ignore
        const QUrlQuery query(url);
        if (query.hasQueryItem(QStringLiteral("back"))) {
            QTimer::singleShot(0, this, [this] {
                if (history()->canGoBack()) triggerAction(QWebEnginePage::Back);
                else load(QUrl(QStringLiteral("about:blank")));
            });
            return true;
        }
        const QUrl target = QUrl::fromEncoded(QByteArray::fromPercentEncoding(query.queryItemValue(QStringLiteral("u")).toLatin1()));
        if (target.isValid() && (target.scheme() == QLatin1String("http") || target.scheme() == QLatin1String("https"))) {
            safetyAllowed_.insert(target.host().toLower());
            QTimer::singleShot(0, this, [this, target] { load(target); });
        }
        return true;
    }
    if (!safety_ || safetyAllowed_.contains(url.host().toLower())) return false;
    const privacy::SafetyVerdict verdict = safety_->check(url);
    if (verdict.level == privacy::SafetyVerdict::Level::Safe) return false;
    emit navigationBlocked(url);
    QTimer::singleShot(0, this, [this, url, verdict] { showInternalHtml(warningPageHtml(url, verdict, safetyNonce_)); });
    return true;
}

// Replaces the user script that hides ads for the site about to load. The style element is added as soon as the
// document exists (before the first paint), so the hidden elements never flash.
void BrowserPage::applyCosmetic(const QUrl &url)
{
    static const QString name = QStringLiteral("dmu-cosmetic");
    const auto old = scripts().find(name);
    for (const QWebEngineScript &script : old) scripts().remove(script);
    if (!cosmetic_ || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))) return;
    const QString css = cosmetic_->cssFor(url.host());
    if (css.isEmpty()) return;
    const QString literal = QString::fromUtf8(QJsonDocument(QJsonArray{css}).toJson(QJsonDocument::Compact));  // ["..."]
    QWebEngineScript script;
    script.setName(name);
    script.setInjectionPoint(QWebEngineScript::DocumentCreation);
    script.setWorldId(QWebEngineScript::ApplicationWorld);
    script.setRunsOnSubFrames(false);
    script.setSourceCode(QStringLiteral(
        "(function(){var css=%1[0];function put(){var r=document.head||document.documentElement;"
        "if(!r)return false;var s=document.createElement('style');s.textContent=css;r.appendChild(s);return true}"
        "if(!put()){var o=new MutationObserver(function(){if(put())o.disconnect()});"
        "o.observe(document,{childList:true,subtree:true})}})();").arg(literal));
    scripts().insert(script);
}

} // namespace dmu
