#pragma once

#include "core/policy.h"

#include <QElapsedTimer>
#include <QWebEnginePage>
#include <functional>

namespace dmu {

class BrowserPage final : public QWebEnginePage
{
    Q_OBJECT

public:
    using WindowFactory = std::function<QWebEnginePage *(WebWindowType)>;

    BrowserPage(QWebEngineProfile *profile, const Policy *policy, QObject *parent);

    void setWindowFactory(WindowFactory factory) { windowFactory_ = std::move(factory); }

    // Loads trusted, app-generated HTML (start page, block page).
    void showInternalHtml(const QString &html);

signals:
    void navigationBlocked(const QUrl &url);

protected:
    QWebEnginePage *createWindow(WebWindowType type) override;
    bool acceptNavigationRequest(const QUrl &url, NavigationType type,
                                 bool isMainFrame) override;

private:
    bool allowPopup();

    const Policy *policy_;
    WindowFactory windowFactory_;
    bool loadingInternal_{false};
    int popupCount_{0};
    QElapsedTimer popupWindow_;
};

} // namespace dmu
