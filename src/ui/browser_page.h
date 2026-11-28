#pragma once

#include "core/policy.h"

#include <QElapsedTimer>
#include <QSet>
#include <QWebEnginePage>
#include <functional>

namespace dmu::privacy { class PrivacyStatsStore; }

namespace dmu::privacy { class CosmeticFilters; class SafeBrowsing; }

namespace dmu {

class BrowserPage final : public QWebEnginePage
{
    Q_OBJECT

public:
    using WindowFactory = std::function<QWebEnginePage *(WebWindowType)>;

    BrowserPage(QWebEngineProfile *profile, const Policy *policy, QObject *parent);

    void setWindowFactory(WindowFactory factory) { windowFactory_ = std::move(factory); }

    // Records page loads and fingerprinting attempts (markers from the shield script). Null = off.
    void setStatsStore(privacy::PrivacyStatsStore *store);
    // Folder with saved offline copies (.mhtml); the only place a main-frame file: URL may load from. Empty = none.
    static void setOfflineDirectory(const QString &path);
    static bool isOfflineCopy(const QUrl &url);

    // Element-hiding filters; the CSS for the host of every main-frame navigation is injected before the page renders.
    void setCosmeticFilters(const privacy::CosmeticFilters *filters) { cosmetic_ = filters; }

    // Called before a main-frame navigation proceeds; returning true means the hook handled it (e.g. moved it to a
    // container) and the page must not load it.
    using NavigationHook = std::function<bool(const QUrl &, NavigationType)>;
    void setNavigationHook(NavigationHook hook) { navigationHook_ = std::move(hook); }

    // Application mode: links to other sites open in the normal browser, the application stays on its own site.
    void setAppUrl(const QUrl &url) { appUrl_ = url; }

    // Warns before opening a known malicious / suspected phishing address (null = off).
    void setSafeBrowsing(const privacy::SafeBrowsing *safety) { safety_ = safety; }

    // Loads trusted, app-generated HTML (start page, block page).
    void showInternalHtml(const QString &html);

signals:
    void navigationBlocked(const QUrl &url);

protected:
    QWebEnginePage *createWindow(WebWindowType type) override;
    bool acceptNavigationRequest(const QUrl &url, NavigationType type,
                                 bool isMainFrame) override;
    void javaScriptConsoleMessage(JavaScriptConsoleMessageLevel level, const QString &message, int lineNumber,
                                  const QString &sourceId) override;

private:
    NavigationHook navigationHook_;
    QUrl appUrl_;
    bool handleSafety(const QUrl &url);  // true: the navigation is handled (warning shown or override processed)
    void applyCosmetic(const QUrl &url);
    const privacy::SafeBrowsing *safety_{nullptr};
    QSet<QString> safetyAllowed_;  // hosts the user chose to open anyway, until the page object is gone
    QString safetyNonce_;          // secret in the "open anyway" link: a website cannot forge it
    const privacy::CosmeticFilters *cosmetic_{nullptr};
    bool allowPopup();

    const Policy *policy_;
    privacy::PrivacyStatsStore *stats_{};
    WindowFactory windowFactory_;
    bool loadingInternal_{false};
    int popupCount_{0};
    QElapsedTimer popupWindow_;
};

} // namespace dmu
