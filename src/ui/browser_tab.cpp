#include "browser_tab.h"

#include "data/zoom_store.h"
#include <QWebEngineLoadingInfo>
#include "split_pane.h"
#include "tabs/split_layout.h"
#include "web_view.h"

#include "core/url_utils.h"
#include "permission_prompter.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QWheelEvent>
#include <QChildEvent>
#include <QVBoxLayout>
#include <QWebEngineCertificateError>
#include <QWebEngineFindTextResult>
#include <QWebEngineFullScreenRequest>
#include <QWebEngineProfile>
#include <QWebEngineView>
#include <algorithm>

namespace dmu {

namespace {
constexpr double MinimumZoom = 0.25;
constexpr double MaximumZoom = 5.0;
}

BrowserTab::BrowserTab(const TabServices &services, QWidget *parent)
    : QWidget(parent), services_(services), devToolsAllowed_(services.devToolsAllowed)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    progress_ = new QProgressBar(this);
    progress_->setTextVisible(false);
    progress_->setFixedHeight(3);
    progress_->setRange(0, 100);
    progress_->hide();
    layout->addWidget(progress_);

    idle_.start();
    splitter_ = new QSplitter(Qt::Vertical, this);
    contentSplitter_ = new QSplitter(Qt::Horizontal, splitter_);
    splitter_->addWidget(contentSplitter_);
    auto *webView = new WebView(contentSplitter_);
    view_ = webView;
    view_->installEventFilter(this);
    for (QObject *child : view_->children()) {
        if (child->isWidgetType()) child->installEventFilter(this);
    }
    webView->setTranslateAvailable(true);
    webView->setSplitLinkAvailable(true);
    connect(webView, &WebView::splitLinkRequested, this, [this](const QUrl &url) { openSplit(url); });
    // Посилання з бічної панелі можна скинути на основну сторінку (і навпаки): лише адреса, яку щойно наводили в іншій панелі.
    webView->setLinkDropAcceptor([this](const QUrl &url) { return pane_ && !paneHovered_.isEmpty() && url == paneHovered_; });
    connect(webView, &WebView::linkDropped, this, [this](const QUrl &url) {
        paneHovered_.clear();
        view_->load(url);
    });
    contentSplitter_->setChildrenCollapsible(false);
    connect(contentSplitter_, &QSplitter::splitterMoved, this, [this] { clampSplitRatio(); });
    connect(webView, &WebView::searchRequested, this, &BrowserTab::searchRequested);
    connect(webView, &WebView::translateRequested, this, &BrowserTab::translateRequested);
    connect(webView, &WebView::mouseGestureRequested, this, &BrowserTab::mouseGestureRequested);
    page_ = new BrowserPage(services.profile, services.policy, view_);
    page_->setWindowFactory(services.windowFactory);
    page_->setStatsStore(services.stats);
    page_->setCosmeticFilters(services.cosmetic);
    page_->setSafeBrowsing(services.safety);
    page_->setAppUrl(services.appUrl);
    if (services.navigationHook) page_->setNavigationHook(services.navigationHook);
    view_->setPage(page_);
    contentSplitter_->addWidget(view_);
    layout->addWidget(splitter_, 1);

    buildFindBar(this);
    layout->addWidget(findBar_);

    if (services.prompter) services.prompter->attach(page_);

    connect(view_, &QWebEngineView::titleChanged, this, &BrowserTab::titleChanged);
    connect(view_, &QWebEngineView::urlChanged, this, [this](const QUrl &url) {
        // Navigating to a real page ends reader mode (the reader view itself is an internal page).
        if (!url::isInternalUrl(url)) readerOrigin_.clear();
        emit urlChanged(url);
    });
    connect(view_, &QWebEngineView::iconChanged, this, &BrowserTab::iconChanged);

    connect(view_, &QWebEngineView::loadStarted, this, [this] {
        translation_ = TranslationState::Idle;  // a new document is never translated yet
        loading_ = true;
        progress_->setValue(0);
        progress_->show();
        emit loadStateChanged(true);
    });
    connect(view_, &QWebEngineView::loadProgress, this, [this](int value) {
        progress_->setValue(value);
        emit navigationStateChanged();
    });
    // Load failures are classified by their error domain: only a real connection
    // failure of an https page may lead to the "open over HTTP" offer.
    connect(page_, &QWebEnginePage::loadingChanged, this, [this](const QWebEngineLoadingInfo &info) {
        // (A failed load is reported with isErrorPage() == true: do not filter on it.)
        if (info.status() != QWebEngineLoadingInfo::LoadFailedStatus || isInternal()) return;
        const QUrl failed = info.url();
        constexpr int ErrAborted = -3;  // navigation replaced or cancelled by the user
        if (info.errorCode() == ErrAborted) return;

        if (failed.scheme() == QLatin1String("https")
            && info.errorDomain() == QWebEngineLoadingInfo::ConnectionErrorDomain) {
            emit httpsLoadFailed(failed);
        }
    });
    connect(view_, &QWebEngineView::loadFinished, this, [this](bool ok) {
        loading_ = false;
        progress_->hide();
        emit loadStateChanged(false);
        emit navigationStateChanged();
        if (ok && !isInternal()) emit pageVisited(url(), title());
    });

    connect(page_, &QWebEnginePage::fullScreenRequested, this,
            [this](QWebEngineFullScreenRequest request) {
        request.accept();
        emit fullScreenToggled(request.toggleOn());
    });
    connect(page_, &QWebEnginePage::certificateError, this,
            [this](QWebEngineCertificateError error) {
        // Never allow bypassing certificate errors in a commercial build.
        error.rejectCertificate();
        emit statusMessage(QStringLiteral("Помилка сертифіката: %1 (%2)")
                               .arg(error.description(), error.url().host()));
    });
    connect(page_, &BrowserPage::navigationBlocked, this, [this](const QUrl &blocked) {
        emit statusMessage(QStringLiteral("Навігацію заблоковано: ") + blocked.toDisplayString());
    });
    connect(page_, &QWebEnginePage::linkHovered, this, [this](const QUrl &link) {
        mainHovered_ = link;
        emit statusMessage(link.toDisplayString());
    });
}

void BrowserTab::openSplit(const QUrl &url)
{
    if (!pane_) {
        pane_ = new SplitPane(services_, resolver_, contentSplitter_);
        contentSplitter_->addWidget(pane_);
        contentSplitter_->setStretchFactor(0, 1);
        contentSplitter_->setStretchFactor(1, 1);
        const int half = qMax(1, contentSplitter_->width() / 2);
        contentSplitter_->setSizes({half, half});
        pane_->view()->setLinkDropAcceptor([this](const QUrl &url) { return !mainHovered_.isEmpty() && url == mainHovered_; });
        connect(pane_, &SplitPane::linkHovered, this, [this](const QUrl &link) { paneHovered_ = link; });
        connect(pane_, &SplitPane::linkDropped, this, [this](const QUrl &url) {
            mainHovered_.clear();
            if (pane_) pane_->load(url);
        });
        connect(pane_, &SplitPane::closeRequested, this, &BrowserTab::closeSplit);
        connect(pane_, &SplitPane::statusMessage, this, &BrowserTab::statusMessage);
        connect(pane_, &SplitPane::pageVisited, this, &BrowserTab::pageVisited);
        emit splitStateChanged(true);
    }
    pane_->show();
    if (url.isValid() && !url.isEmpty()) {
        pane_->load(url);
        pane_->view()->setFocus();
    } else {
        pane_->focusAddress();
    }
}

void BrowserTab::closeSplit()
{
    if (!pane_) return;
    pane_->deleteLater();
    pane_ = nullptr;
    paneHovered_.clear();
    emit splitStateChanged(false);
}

// Межі пропорцій спільні з Android (tabs::SplitLayout: 20–80 %).
void BrowserTab::clampSplitRatio()
{
    const QList<int> sizes = contentSplitter_->sizes();
    if (sizes.size() != 2 || sizes[0] + sizes[1] <= 0) return;
    const double ratio = static_cast<double>(sizes[0]) / (sizes[0] + sizes[1]);
    const double clamped = tabs::SplitLayout{}.withRatio(ratio).ratio;
    if (!qFuzzyCompare(ratio + 1.0, clamped + 1.0)) rebalanceSplit(clamped);
}

void BrowserTab::rebalanceSplit(double ratio)
{
    const int total = contentSplitter_->orientation() == Qt::Horizontal ? contentSplitter_->width() : contentSplitter_->height();
    const int first = static_cast<int>(total * ratio);
    contentSplitter_->setSizes({first, qMax(1, total - first)});
}

void BrowserTab::swapSplitPanes()
{
    if (!pane_) return;
    const QList<int> sizes = contentSplitter_->sizes();
    const bool paneIsFirst = contentSplitter_->indexOf(pane_) == 0;
    contentSplitter_->insertWidget(paneIsFirst ? 1 : 0, pane_);
    if (sizes.size() == 2) contentSplitter_->setSizes({sizes[1], sizes[0]});
}

void BrowserTab::toggleSplitOrientation()
{
    if (!pane_) return;
    contentSplitter_->setOrientation(contentSplitter_->orientation() == Qt::Horizontal ? Qt::Vertical : Qt::Horizontal);
    rebalanceSplit(0.5);
}

void BrowserTab::resetSplitRatio()
{
    if (pane_) rebalanceSplit(0.5);
}

void BrowserTab::toggleSplit()
{
    if (pane_) closeSplit();
    else openSplit();
}

void BrowserTab::buildFindBar(QWidget *container)
{
    findBar_ = new QWidget(container);
    auto *row = new QHBoxLayout(findBar_);
    row->setContentsMargins(6, 3, 6, 3);

    findInput_ = new QLineEdit(findBar_);
    findInput_->setPlaceholderText(QStringLiteral("Знайти на сторінці"));
    findInput_->setClearButtonEnabled(true);
    findStatus_ = new QLabel(findBar_);
    auto *previous = new QPushButton(QStringLiteral("↑"), findBar_);
    auto *next = new QPushButton(QStringLiteral("↓"), findBar_);
    auto *close = new QPushButton(QStringLiteral("✕"), findBar_);
    for (auto *button : {previous, next, close}) button->setFixedWidth(32);

    row->addWidget(findInput_, 1);
    row->addWidget(findStatus_);
    row->addWidget(previous);
    row->addWidget(next);
    row->addWidget(close);
    findBar_->hide();

    connect(findInput_, &QLineEdit::textChanged, this, [this] { runFind(true); });
    connect(findInput_, &QLineEdit::returnPressed, this, [this] { runFind(true); });
    connect(next, &QPushButton::clicked, this, [this] { runFind(true); });
    connect(previous, &QPushButton::clicked, this, [this] { runFind(false); });
    connect(close, &QPushButton::clicked, this, [this] {
        findBar_->hide();
        page_->findText({});
        view_->setFocus();
    });
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), findBar_);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, close, &QPushButton::click);

    connect(page_, &QWebEnginePage::findTextFinished, this,
            [this](const QWebEngineFindTextResult &result) {
        findStatus_->setText(findInput_->text().isEmpty()
            ? QString()
            : QStringLiteral("%1/%2").arg(result.activeMatch()).arg(result.numberOfMatches()));
    });
}

void BrowserTab::runFind(bool forward)
{
    QWebEnginePage::FindFlags flags;
    if (!forward) flags |= QWebEnginePage::FindBackward;
    page_->findText(findInput_->text(), flags);
}

void BrowserTab::showFindBar()
{
    findBar_->show();
    findInput_->setFocus();
    findInput_->selectAll();
}

void BrowserTab::load(const QUrl &target) { view_->setUrl(target); }

void BrowserTab::showInternalHtml(const QString &html) { page_->showInternalHtml(html); }

QUrl BrowserTab::url() const { return deferredUrl_.isEmpty() ? view_->url() : deferredUrl_; }
QString BrowserTab::title() const
{
    return deferredUrl_.isEmpty() ? view_->title() : deferredUrl_.host();
}

void BrowserTab::activateDeferred()
{
    if (deferredUrl_.isEmpty()) return;
    const QUrl url = deferredUrl_;
    deferredUrl_.clear();
    view_->load(url);
}

BrowserTab::SleepState BrowserTab::sleepState() const
{
    switch (page_->lifecycleState()) {
    case QWebEnginePage::LifecycleState::Frozen: return SleepState::Frozen;
    case QWebEnginePage::LifecycleState::Discarded: return SleepState::Discarded;
    default: return SleepState::Awake;
    }
}

bool BrowserTab::canSleep() const
{
    return deferredUrl_.isEmpty() && !loading_ && !page_->recentlyAudible() && !pane_
        && !(devToolsView_ && devToolsView_->isVisible());
}

void BrowserTab::sleep(bool discard)
{
    if (!deferredUrl_.isEmpty()) return;
    // Qt allows a lifecycle change only for hidden pages; the tab widget hides background tabs.
    page_->setLifecycleState(discard ? QWebEnginePage::LifecycleState::Discarded
                                     : QWebEnginePage::LifecycleState::Frozen);
}

void BrowserTab::wake()
{
    if (page_->lifecycleState() != QWebEnginePage::LifecycleState::Active) {
        page_->setLifecycleState(QWebEnginePage::LifecycleState::Active);
    }
}
bool BrowserTab::isInternal() const { return deferredUrl_.isEmpty() && url::isInternalUrl(view_->url()); }

void BrowserTab::zoomBy(double delta)
{
    view_->setZoomFactor(std::clamp(view_->zoomFactor() + delta, MinimumZoom, MaximumZoom));
    emit statusMessage(QStringLiteral("Масштаб: %1%").arg(qRound(view_->zoomFactor() * 100)));
    emit zoomChanged(view_->zoomFactor());
}

void BrowserTab::zoomStep(int direction)
{
    view_->setZoomFactor(std::clamp(steppedZoom(view_->zoomFactor(), direction), MinimumZoom, MaximumZoom));
    emit statusMessage(QStringLiteral("Масштаб: %1%").arg(qRound(view_->zoomFactor() * 100)));
    emit zoomChanged(view_->zoomFactor());
}

// Ctrl + wheel zooms the page (touchpads send many small deltas: one step per 120 units).
bool BrowserTab::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == view_ && event->type() == QEvent::ChildAdded) {
        if (auto *child = static_cast<QChildEvent *>(event)->child(); child && child->isWidgetType()) child->installEventFilter(this);
    } else if (event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (wheel->modifiers().testFlag(Qt::ControlModifier)) {
            wheelZoomRemainder_ += wheel->angleDelta().y();
            while (wheelZoomRemainder_ >= 120) { zoomStep(+1); wheelZoomRemainder_ -= 120; }
            while (wheelZoomRemainder_ <= -120) { zoomStep(-1); wheelZoomRemainder_ += 120; }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void BrowserTab::resetZoom()
{
    view_->setZoomFactor(1.0);
    emit zoomChanged(1.0);
}

void BrowserTab::toggleDevTools()
{
    if (!devToolsAllowed_) return;
    if (!devToolsView_) {
        devToolsView_ = new QWebEngineView(splitter_);
        auto *devPage = new QWebEnginePage(page_->profile(), devToolsView_);
        devToolsView_->setPage(devPage);
        page_->setDevToolsPage(devPage);
        splitter_->addWidget(devToolsView_);
        splitter_->setSizes({600, 300});
        return;
    }
    devToolsView_->setVisible(!devToolsView_->isVisible());
}

void BrowserTab::printToPdf(const QString &path) { page_->printToPdf(path); }

void BrowserTab::setMouseGesturesEnabled(bool on)
{
    if (auto *web = qobject_cast<WebView *>(view_)) web->setMouseGesturesEnabled(on);
}

} // namespace dmu
