#pragma once

#include "browser_page.h"

#include <QIcon>
#include <QUrl>
#include <QDateTime>
#include <QElapsedTimer>
#include <QUrl>
#include <QWebEnginePage>
#include <QWidget>
#include <functional>

class QLabel;
class QLineEdit;
class QProgressBar;
class QSplitter;
class QWebEngineProfile;
class QWebEngineView;

namespace dmu::privacy { class CosmeticFilters; class SafeBrowsing; }

namespace dmu {

class PermissionPrompter;
class SplitPane;

namespace privacy { class PrivacyStatsStore; }

struct TabServices {
    QWebEngineProfile *profile{};
    const Policy *policy{};
    PermissionPrompter *prompter{};
    privacy::PrivacyStatsStore *stats{};
    const privacy::CosmeticFilters *cosmetic{};
    const privacy::SafeBrowsing *safety{};
    QUrl appUrl;  // application mode
    std::function<bool(const QUrl &, QWebEnginePage::NavigationType)> navigationHook;  // e.g. site -> container rules
    BrowserPage::WindowFactory windowFactory;
    bool devToolsAllowed{true};
};

class BrowserTab final : public QWidget
{
    Q_OBJECT

public:
    explicit BrowserTab(const TabServices &services, QWidget *parent = nullptr);

    BrowserPage *page() const { return page_; }
    QWebEngineView *view() const { return view_; }
    void setMouseGesturesEnabled(bool on);

    void load(const QUrl &url);
    void showInternalHtml(const QString &html);

    QUrl url() const;
    QString title() const;
    bool isInternal() const;

    // In-page translation state of the current document (reset on navigation).
    enum class TranslationState { Idle, Working, Done, Failed };
    TranslationState translationState() const { return translation_; }
    const QString &translationTarget() const { return translationTarget_; }
    const QString &translationSource() const { return translationSource_; }
    const QString &translationError() const { return translationError_; }
    void setTranslation(TranslationState state, const QString &target = {},
                        const QString &source = {}, const QString &error = {})
    {
        translation_ = state;
        translationTarget_ = target;
        translationSource_ = source;
        translationError_ = error;
    }
    bool isLoading() const { return loading_; }

    void zoomBy(double delta);
    void zoomStep(int direction);  // browser-style steps, see steppedZoom()
    void resetZoom();
    void showFindBar();
    void toggleDevTools();
    void printToPdf(const QString &path);

    // Sleeping tabs: background pages are frozen (CPU stops) or discarded (memory
    // is freed; the page reloads when the tab is shown again).
    enum class SleepState { Awake, Frozen, Discarded };
    SleepState sleepState() const;
    bool canSleep() const;  // not loading, not playing audio, no DevTools / split pane
    void sleep(bool discard);
    void wake();
    void markActive() { idle_.restart(); lastActiveMs_ = QDateTime::currentMSecsSinceEpoch(); }
    qint64 lastActiveMs() const { return lastActiveMs_; }
    void setLastActiveMs(qint64 ms) { lastActiveMs_ = ms; }  // restored from the previous session
    qint64 idleMilliseconds() const { return idle_.elapsed(); }

    // Pinned tabs stay at the left, show a short label and are not closed by the "x" button.
    bool isPinned() const { return pinned_; }
    void setPinned(bool pinned) { pinned_ = pinned; }

    // Reader mode: the page this reader view was made from (empty when not reading).
    const QUrl &readerOrigin() const { return readerOrigin_; }
    void setReaderOrigin(const QUrl &origin) { readerOrigin_ = origin; }
    bool isReader() const { return !readerOrigin_.isEmpty(); }

    // Lazy session restore: the URL is loaded when the tab is first shown.
    void setDeferredUrl(const QUrl &url) { deferredUrl_ = url; }
    bool hasDeferredUrl() const { return !deferredUrl_.isEmpty(); }
    void activateDeferred();

    // Split screen: a second page next to the main one.
    void setAddressResolver(std::function<QUrl(const QString &)> resolver) { resolver_ = std::move(resolver); }
    void openSplit(const QUrl &url = {});
    void closeSplit();
    void toggleSplit();
    bool isSplit() const { return pane_ != nullptr; }
    void swapSplitPanes();
    void toggleSplitOrientation();
    void resetSplitRatio();

signals:
    void titleChanged(const QString &title);
    void urlChanged(const QUrl &url);
    void iconChanged(const QIcon &icon);
    void loadStateChanged(bool loading);
    void navigationStateChanged();
    void pageVisited(const QUrl &url, const QString &title);
    void statusMessage(const QString &text);
    void fullScreenToggled(bool on);
    void zoomChanged(double factor);
    void httpsLoadFailed(const QUrl &url);
    void searchRequested(const QString &text);
    void translateRequested();
    void mouseGestureRequested(const QString &path);
    void splitStateChanged(bool open);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    int wheelZoomRemainder_{0};
    TranslationState translation_{TranslationState::Idle};
    QString translationTarget_;
    QString translationSource_;
    QString translationError_;
    void buildFindBar(QWidget *container);
    void runFind(bool forward);

    BrowserPage *page_{};
    QWebEngineView *view_{};
    QWebEngineView *devToolsView_{};
    QSplitter *splitter_{};
    QSplitter *contentSplitter_{};
    SplitPane *pane_{};
    QUrl mainHovered_;
    QUrl paneHovered_;
    void clampSplitRatio();
    void rebalanceSplit(double ratio);
    QUrl deferredUrl_;
    QUrl readerOrigin_;
    bool pinned_{false};
    QElapsedTimer idle_;
    qint64 lastActiveMs_{QDateTime::currentMSecsSinceEpoch()};
    TabServices services_;
    std::function<QUrl(const QString &)> resolver_;
    QProgressBar *progress_{};
    QWidget *findBar_{};
    QLineEdit *findInput_{};
    QLabel *findStatus_{};
    bool loading_{false};
    bool devToolsAllowed_{true};
};

} // namespace dmu
