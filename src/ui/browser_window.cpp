#include "browser_window.h"

#include "window_geometry.h"

#include "core/app_info.h"
#include "core/reading_stats.h"
#include "core/webapp.h"
#include "core/json_io.h"
#include "core/reader.h"
#include "core/translate.h"
#include "core/url_utils.h"
#include "data/url_record_store.h"
#include "data/zoom_store.h"
#include "net/download_manager.h"
#include "net/filter_interceptor.h"
#include "extensions/extension_store.h"
#include "ui/appearance_dialog.h"
#include "ui/theme.h"
#include "ui/page_capture.h"
#include "ui/region_selector.h"
#include "ui/screenshot_dialog.h"
#include "ui/cookies_dialog.h"
#include "data/permission_store.h"
#include "ui/permissions_dialog.h"
#include "ui/privacy_dashboard_dialog.h"
#include "ui/qr_dialog.h"
#include "privacy/site_utils.h"
#include "privacy/stats_store.h"
#include "ui/extensions_dialog.h"
#include "ui/tab_search_dialog.h"
#include "net/text_translator.h"
#include "net/tor_manager.h"
#include "security/password_vault.h"
#include "browser_tab.h"
#include "downloads_dialog.h"
#include "net/cookie_header.h"
#include "library_dialog.h"
#include "permission_prompter.h"
#include "settings_dialog.h"
#include "speech_panel.h"
#include "start_page.h"
#include "tab_widget.h"
#include "reading_center.h"

#include <QAbstractButton>
#include <QAction>
#include <QClipboard>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QCompleter>
#include <QIcon>
#include <QCoreApplication>
#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QFrame>
#include <QUrlQuery>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QCursor>
#include <QMenu>
#include <QTimer>
#include <QPointer>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStringListModel>
#include <QTcpSocket>
#include <QToolBar>
#include <QToolButton>
#include <QWebEngineCookieStore>
#include <QWebEngineHistory>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QWebEngineSettings>
#include <QWebEngineView>
#include <QtWebEngineCore/qtwebenginecoreglobal.h>

namespace dmu {

namespace {
constexpr int MaximumTabs = 60;
constexpr int SessionSaveDelayMs = 2000;
constexpr int StatusTimeoutMs = 4000;
constexpr int MaximumClosedTabs = 20;
constexpr int StartShortcuts = 8;

QString tabLabel(const QString &title)
{
    return title.isEmpty() ? QStringLiteral("Нова вкладка") : title.left(32);
}

void applyProfileSettings(QWebEngineSettings *s, bool tor, bool webgl)
{
    using A = QWebEngineSettings;
    s->setAttribute(A::JavascriptCanAccessClipboard, false);
    s->setAttribute(A::LocalContentCanAccessRemoteUrls, false);
    s->setAttribute(A::LocalContentCanAccessFileUrls, false);
    s->setAttribute(A::DnsPrefetchEnabled, false);
    s->setAttribute(A::PluginsEnabled, false);
    s->setAttribute(A::HyperlinkAuditingEnabled, false);
    s->setAttribute(A::AllowRunningInsecureContent, false);
    s->setAttribute(A::FullScreenSupportEnabled, true);
    s->setAttribute(A::PdfViewerEnabled, true);
    s->setAttribute(A::WebRTCPublicInterfacesOnly, tor);
    s->setAttribute(A::ScreenCaptureEnabled, !tor);
    s->setAttribute(A::WebGLEnabled, webgl && !tor);
    s->setAttribute(A::Accelerated2dCanvasEnabled, !tor);
}
} // namespace

BrowserWindow::BrowserWindow(LaunchOptions options, Policy policy, QString dataRoot,
                             QWidget *parent)
    : QMainWindow(parent),
      options_(std::move(options)),
      policy_(std::move(policy)),
      dataRoot_(std::move(dataRoot)),
      profileRoot_(dataRoot_ + QStringLiteral("/profiles/") + options_.profile),
      blockThirdPartyCookies_(std::make_shared<std::atomic<bool>>(true))
{
    userSettings_ = loadSettings(dataRoot_ + QStringLiteral("/settings.ini"));
    settings_ = applyPolicy(userSettings_, policy_);
    theme::apply(settings_);
    recordHistory_ = !options_.isEphemeral() && policy_.allowHistory
        && !settings_.clearDataOnExit;

    setWindowTitle(appName());
    setWindowIcon(QIcon(QStringLiteral(":/icons/dmu.png")));
    // Size and position of the previous session (persistent windows only); otherwise a size that fits the screen:
    // a fixed 1440x900 does not fit small laptops or high scaling, and the window edges end up off the screen.
    const QString geometryFile = dataRoot_ + QStringLiteral("/window.ini");
    bool restored = false;
    if (!options_.isEphemeral()) {
        restored = restoreGeometry(QSettings(geometryFile, QSettings::IniFormat).value(QStringLiteral("geometry")).toByteArray());
    }
    if (!restored) {
        const QScreen *screen = QGuiApplication::primaryScreen();
        setGeometry(initialWindowRect(screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720)));
    }

    tabs_ = new TabWidget(this);
    {
        auto *central = new QWidget(this);
        auto *box = new QVBoxLayout(central);
        box->setContentsMargins(0, 0, 0, 0);
        box->setSpacing(0);
        setupTranslateBar(central);
        box->addWidget(translateBar_);
        speechPanel_ = new SpeechPanel(central);
        box->addWidget(speechPanel_);
        readingCenter_ = new ReadingCenter(central);
        box->addWidget(readingCenter_);
        box->addWidget(tabs_, 1);
        setCentralWidget(central);
    }
    speechPanel_->setSettings(settings_.speechRate, settings_.speechPitch, settings_.speechVoice);
    connect(readingCenter_, &ReadingCenter::readRequested, this, [this] { toggleReader(); });
    connect(readingCenter_, &ReadingCenter::listenRequested, this, [this] { speechPanel_->toggle(currentTab()); });
    connect(readingCenter_, &ReadingCenter::summaryRequested, this, [this] { showAssistant(); });
    connect(readingCenter_, &ReadingCenter::offlineRequested, this, [this] {
        if (currentTab()) saveOffline(currentTab(), false);
        QTimer::singleShot(1500, this, [this] { refreshReadingCenter(); });  // the copy is written asynchronously
    });
    connect(readingCenter_, &ReadingCenter::closeRequested, this, [this] { readingCenter_->hide(); });
    connect(speechPanel_, &SpeechPanel::message, this, [this](const QString &text) { statusBar()->showMessage(text, 6000); });
    connect(speechPanel_, &SpeechPanel::settingsChanged, this, [this](int rate, int pitch, const QString &voice) {
        userSettings_.speechRate = settings_.speechRate = rate;
        userSettings_.speechPitch = settings_.speechPitch = pitch;
        userSettings_.speechVoice = settings_.speechVoice = voice;
        if (!options_.isEphemeral()) saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_);
    });
    prompter_ = new PermissionPrompter(this, this);
    downloads_ = new DownloadManager(this, this);

    const QString persistentRoot = options_.isEphemeral() ? QString() : profileRoot_;
    permissions_ = new PermissionStore(
        persistentRoot.isEmpty() ? QString() : persistentRoot + "/permissions.json", this);
    prompter_->setStore(permissions_);
    // Statistics are neither collected in private / Tor windows nor when data is wiped on exit.
    if (!options_.isEphemeral() && !settings_.clearDataOnExit) {
        privacyStats_ = new privacy::PrivacyStatsStore(persistentRoot + QStringLiteral("/privacy_stats.json"), this);
    }
    bookmarks_ = new UrlRecordStore(
        persistentRoot.isEmpty() ? QString() : persistentRoot + "/bookmarks.json", 2000, this);
    history_ = new UrlRecordStore(
        recordHistory_ ? persistentRoot + "/history.json" : QString(), 50000, this);
    if (!persistentRoot.isEmpty()) syncService_ = std::make_shared<sync::SyncService>(persistentRoot);

    // Extensions are kept out of private and Tor windows (they see page content).
    if (policy_.allowExtensions && !options_.isEphemeral()) {
        extensions_ = new ExtensionStore(dataRoot_ + QStringLiteral("/extensions"), this);
        connect(extensions_, &ExtensionStore::changed, this, &BrowserWindow::applyExtensions);
    }

    zoom_ = new ZoomStore(persistentRoot.isEmpty() ? QString() : persistentRoot + "/zoom.json");

    setupProfile();
    cookies_ = new CookieList(profile_->cookieStore(), this);  // watches cookies from the start
    // Власний рушій завантажень (частини, черга, ліміт). У Tor-вікнах його немає: власна мережа Qt
    // обійшла б проксі WebEngine і розкрила б справжню IP-адресу, тому там лишається завантаження WebEngine.
    if (!options_.tor) {
        downloads_->enableEngine(
            QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) + QStringLiteral("/DMU"),
            persistentRoot.isEmpty() ? QString() : persistentRoot + QStringLiteral("/downloads.json"),
            !persistentRoot.isEmpty(),
            [this](const QUrl &url) {
                return cookies_ ? cookieHeaderFor(url, cookies_->cookies(), QDateTime::currentMSecsSinceEpoch()) : QByteArray();
            });
    }
    setupToolbar();
    if (options_.isApp()) {  // a site as an application: no toolbar and no tab bar, the window is the page
        toolbar_->setVisible(false);
        tabs_->tabBar()->setVisible(false);
    }
    setupActions();
    setupStatusBar();

    connect(tabs_, &QTabWidget::currentChanged, this, [this] {
        updateAddress();
        updateNavigationButtons();
        updateBookmarkButton();
        activateCurrentTab();
        updateWindowTitle();
        refreshTranslateBar();
        speechPanel_->tabChanged(currentTab());
        if (splitButton_) splitButton_->setChecked(currentTab() && currentTab()->isSplit());
        updateReaderButton();
        scheduleSessionSave();
    });
    connect(tabs_, &QTabWidget::tabCloseRequested, this, [this](int index) {
        const BrowserTab *tab = tabAt(index);
        if (tab && tab->isPinned()) {  // the "x" never closes a pinned tab by accident
            statusBar()->showMessage(QStringLiteral("Вкладку закріплено: відкріпіть її або натисніть Ctrl+W."), StatusTimeoutMs);
            return;
        }
        closeTab(index);
    });
    connect(tabs_, &TabWidget::tabContextMenuRequested, this, &BrowserWindow::showTabMenu);
    {
        auto *newTab = new QToolButton(tabs_);
        newTab->setText(QStringLiteral("+"));
        newTab->setToolTip(QStringLiteral("Нова вкладка (Ctrl+T)"));
        newTab->setAutoRaise(true);
        tabs_->setCornerWidget(newTab, Qt::TopLeftCorner);
        connect(newTab, &QToolButton::clicked, this, [this] { openTab(QUrl()); });
    }
    connect(downloads_, &DownloadManager::message, this,
            [this](const QString &text) { statusBar()->showMessage(text, StatusTimeoutMs); });
    connect(bookmarks_, &UrlRecordStore::changed, this, [this] {
        updateBookmarkButton();
        updateCompleter();
    });
    connect(history_, &UrlRecordStore::changed, this, &BrowserWindow::updateCompleter);

    sessionTimer_.setSingleShot(true);
    sessionTimer_.setInterval(SessionSaveDelayMs);
    connect(&sessionTimer_, &QTimer::timeout, this, &BrowserWindow::saveSession);

    applySettings();
    permissionSweepTimer_.setInterval(60 * 1000);
    connect(&permissionSweepTimer_, &QTimer::timeout, this, &BrowserWindow::sweepPermissions);
    permissionSweepTimer_.start();
    sweepPermissions();
    if (syncService_) {
        syncTimer_.setInterval(60 * 1000);
        connect(&syncTimer_, &QTimer::timeout, this, &BrowserWindow::autoSyncIfDue);
        syncTimer_.start();
        QTimer::singleShot(5000, this, &BrowserWindow::autoSyncIfDue);
    }
    sleepTimer_ = new QTimer(this);
    sleepTimer_->setInterval(30 * 1000);
    connect(sleepTimer_, &QTimer::timeout, this, &BrowserWindow::checkSleepingTabs);
    sleepTimer_->start();
    startInitialTabs();
    if (options_.tor) checkTorProxy();
}

BrowserWindow::~BrowserWindow()
{
    // Chromium's IO thread must not touch the statistics store once it is being destroyed.
    if (filter_) filter_->setStatsStore(nullptr);
    if (profile_) profile_->cookieStore()->setCookieFilter({});
    delete zoom_;
}

void BrowserWindow::openExternalUrls(const QList<QUrl> &urls)
{
    for (const QUrl &url : urls) openTab(url);
    raise();
    activateWindow();
    if (isMinimized()) showNormal();
}

// ---------------------------------------------------------------- profile

void BrowserWindow::setupProfile()
{
    const bool memoryOnly = options_.isEphemeral() || settings_.clearDataOnExit;
    profile_ = memoryOnly
        ? new QWebEngineProfile(this)                       // off-the-record
        : new QWebEngineProfile(options_.profile, this);

    if (memoryOnly) {
        profile_->setHttpCacheType(QWebEngineProfile::MemoryHttpCache);
        profile_->setPersistentCookiesPolicy(QWebEngineProfile::NoPersistentCookies);
    } else {
        QDir().mkpath(profileRoot_ + "/cache");
        QDir().mkpath(profileRoot_ + "/storage");
        profile_->setPersistentStoragePath(profileRoot_ + "/storage");
        profile_->setCachePath(profileRoot_ + "/cache");
        profile_->setHttpCacheType(QWebEngineProfile::DiskHttpCache);
        profile_->setPersistentCookiesPolicy(QWebEngineProfile::AllowPersistentCookies);
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // Permission decisions are per request, never stored.
    profile_->setPersistentPermissionsPolicy(
        QWebEngineProfile::PersistentPermissionsPolicy::AskEveryTime);
#endif
    if (options_.tor) profile_->setHttpAcceptLanguage(QStringLiteral("en-US,en;q=0.9"));

    filter_ = new FilterInterceptor(dataRoot_ + QStringLiteral("/filters/hosts.txt"),
                                    policy_.blockedDomains, this);
    filter_->setStatsStore(privacyStats_);
    profile_->setUrlRequestInterceptor(filter_);
    cosmetic_.loadFromFile(dataRoot_ + QStringLiteral("/filters/cosmetic.txt"));
    safety_.loadFromFile(dataRoot_ + QStringLiteral("/filters/malicious.txt"));
    if (!options_.isEphemeral()) forgetSites_.loadFromFile(dataRoot_ + QStringLiteral("/forget_sites.json"));

    auto flag = blockThirdPartyCookies_;
    privacy::PrivacyStatsStore *stats = privacyStats_;
    profile_->cookieStore()->setCookieFilter(
        [flag, stats](const QWebEngineCookieStore::FilterRequest &request) {
            if (stats && request.thirdParty) {
                const QString page = privacy::siteOf(request.firstPartyUrl.host(QUrl::EncodeUnicode));
                if (!page.isEmpty()) stats->noteCookie(page, request.origin.host(QUrl::EncodeUnicode));
            }
            return !(flag->load() && request.thirdParty);
        });

    connect(profile_, &QWebEngineProfile::downloadRequested, downloads_,
            &DownloadManager::handleDownload);
}

void BrowserWindow::applySettings()
{
    filter_->setOptions({settings_.httpsOnly, settings_.sendGpc, settings_.blockTrackers},
                        settings_.httpsExceptions + sessionHttpHosts_);
    *blockThirdPartyCookies_ = settings_.blockThirdPartyCookies;
    applyProfileSettings(profile_->settings(), options_.tor, settings_.webglEnabled);
    downloads_->setConfig({policy_.allowDownloads,
                           settings_.askDownloadLocation,
                           settings_.advancedDownloads,
                           {settings_.downloadParts, settings_.downloadConcurrent, settings_.downloadLimitKbps,
                            settings_.downloadAutoSort}});
    updateCompleter();
    applyExtensions();
    applyShield();
    applyVideoScript();
}

// Fingerprint / geolocation shield: runs at document start in every frame (see resources/js/fingerprint.js).
void BrowserWindow::applyShield()
{
    QWebEngineScriptCollection *collection = profile_->scripts();
    const QString name = QStringLiteral("dmu-shield");
    for (const QWebEngineScript &script : collection->toList()) {
        if (script.name() == name) collection->remove(script);
    }
    if (!settings_.fingerprintProtection && !settings_.approximateLocation) return;

    QFile file(QStringLiteral(":/js/fingerprint.js"));
    if (!file.open(QIODevice::ReadOnly)) return;
    QString source = QString::fromUtf8(file.readAll());
    source.replace(QStringLiteral("__FP__"), settings_.fingerprintProtection ? QStringLiteral("true") : QStringLiteral("false"));
    source.replace(QStringLiteral("__GEO__"), settings_.approximateLocation ? QStringLiteral("true") : QStringLiteral("false"));

    QWebEngineScript script;
    script.setName(name);
    script.setSourceCode(source);
    script.setInjectionPoint(QWebEngineScript::DocumentCreation);
    script.setWorldId(QWebEngineScript::MainWorld);  // it must replace the page's own APIs
    script.setRunsOnSubFrames(true);
    collection->insert(script);
}

void BrowserWindow::sweepPermissions()
{
    const auto revoked = permissions_->sweep(settings_.permissionAutoRevokeDays);
    if (!revoked.isEmpty()) {
        statusBar()->showMessage(QStringLiteral("Скасовано невикористані дозволи сайтів: %1").arg(revoked.size()), StatusTimeoutMs);
    }
}

void BrowserWindow::applyExtensions()
{
    QWebEngineScriptCollection *collection = profile_->scripts();
    const QString prefix = QStringLiteral("dmu-ext:");
    for (const QWebEngineScript &script : collection->toList()) {
        if (script.name().startsWith(prefix)) collection->remove(script);
    }
    if (!extensions_ || !settings_.extensionsEnabled) return;

    for (const InjectableScript &item : extensions_->injectableScripts()) {
        QWebEngineScript script;
        script.setName(item.name);
        script.setSourceCode(item.source);
        script.setInjectionPoint(item.runAt == QLatin1String("document_start") ? QWebEngineScript::DocumentCreation
            : item.runAt == QLatin1String("document_end") ? QWebEngineScript::DocumentReady
            : QWebEngineScript::Deferred);
        script.setWorldId(QWebEngineScript::ApplicationWorld);  // isolated from the page's own JS
        script.setRunsOnSubFrames(item.allFrames);
        collection->insert(script);
    }
}

void BrowserWindow::showExtensions()
{
    if (!extensions_) {
        QMessageBox::information(this, QStringLiteral("Розширення"), QStringLiteral(
            "Розширення недоступні в приватних і Tor-вікнах або вимкнені політикою організації."));
        return;
    }
    ExtensionsDialog dialog(extensions_, this);
    dialog.exec();
}

// ---------------------------------------------------------------- ui setup

QAction *BrowserWindow::createAction(const QString &text, const QKeySequence &shortcut,
                                     std::function<void()> handler)
{
    auto *action = new QAction(text, this);
    if (!shortcut.isEmpty()) action->setShortcut(shortcut);
    connect(action, &QAction::triggered, this, [handler = std::move(handler)] { handler(); });
    addAction(action);
    return action;
}

void BrowserWindow::setupToolbar()
{
    toolbar_ = addToolBar(QStringLiteral("Навігація"));
    toolbar_->setMovable(false);

    const auto makeButton = [this](const QString &text, const QString &tip) {
        auto *button = new QToolButton(this);
        button->setText(text);
        button->setToolTip(tip);
        button->setAutoRaise(true);
        toolbar_->addWidget(button);
        return button;
    };
    backButton_ = makeButton(QStringLiteral("←"), QStringLiteral("Назад (Alt+←)"));
    forwardButton_ = makeButton(QStringLiteral("→"), QStringLiteral("Вперед (Alt+→)"));
    reloadButton_ = makeButton(QStringLiteral("↻"), QStringLiteral("Оновити (F5)"));
    auto *homeButton = makeButton(QStringLiteral("⌂"), QStringLiteral("Домашня сторінка"));

    securityLabel_ = new QLabel(this);
    securityLabel_->setContentsMargins(6, 0, 6, 0);
    toolbar_->addWidget(securityLabel_);

    address_ = new QLineEdit(this);
    address_->setPlaceholderText(QStringLiteral("Пошук або адреса"));
    address_->setClearButtonEnabled(true);
    toolbar_->addWidget(address_);

    completions_ = new QStringListModel(this);
    completer_ = new QCompleter(completions_, this);
    completer_->setCaseSensitivity(Qt::CaseInsensitive);
    completer_->setFilterMode(Qt::MatchContains);
    address_->setCompleter(completer_);

    translateButton_ = makeButton(QStringLiteral("🌐"),
        QStringLiteral("Переклад сторінки (адреса сторінки надсилається в Google Translate)"));
    translateButton_->setPopupMode(QToolButton::InstantPopup);
    {
        auto *menu = new QMenu(translateButton_);
        translateButton_->setMenu(menu);
        connect(menu, &QMenu::aboutToShow, this, [this, menu] {
            menu->clear();
            BrowserTab *tab = currentTab();
            if (!tab) return;
            if (tab->translationState() == BrowserTab::TranslationState::Done) {
                menu->addAction(QStringLiteral("Показати оригінал"), this, [this, tab] { showOriginal(tab); });
                menu->addSeparator();
            }
            menu->addAction(QStringLiteral("Перекласти на %1").arg(translate::languageName(settings_.translateTarget)),
                            this, [this, tab] { translateTab(tab, settings_.translateTarget); });
            QMenu *other = menu->addMenu(QStringLiteral("Перекласти на іншу мову"));
            for (const translate::Language &language : translate::languages()) {
                other->addAction(language.name, this, [this, tab, code = language.code] { translateTab(tab, code); });
            }
            menu->addSeparator();
            menu->addAction(QStringLiteral("Текст сторінки надсилається в Google Translate"))->setEnabled(false);
        });
    }
    readerButton_ = makeButton(QStringLiteral("📖"), QStringLiteral("Режим читання (F9)"));
    readerButton_->setCheckable(true);
    splitButton_ = makeButton(QStringLiteral("◫"), QStringLiteral("Розділений екран (Ctrl+Shift+2)"));
    splitButton_->setCheckable(true);
    bookmarkButton_ = makeButton(QStringLiteral("☆"), QStringLiteral("Додати в закладки (Ctrl+D)"));
    auto *menuButton = makeButton(QStringLiteral("☰"), QStringLiteral("Меню"));
    menuButton->setPopupMode(QToolButton::InstantPopup);
    mainMenu_ = new QMenu(menuButton);
    menuButton->setMenu(mainMenu_);

    connect(backButton_, &QToolButton::clicked, this, [this] {
        if (auto *tab = currentTab()) tab->view()->back();
    });
    connect(forwardButton_, &QToolButton::clicked, this, [this] {
        if (auto *tab = currentTab()) tab->view()->forward();
    });
    connect(reloadButton_, &QToolButton::clicked, this, [this] {
        if (auto *tab = currentTab()) {
            tab->isLoading() ? tab->view()->stop() : tab->view()->reload();
        }
    });
    connect(homeButton, &QToolButton::clicked, this, [this] { goHome(currentTab()); });
    connect(bookmarkButton_, &QToolButton::clicked, this, &BrowserWindow::toggleBookmark);
    connect(splitButton_, &QToolButton::clicked, this, &BrowserWindow::toggleSplitScreen);
    connect(readerButton_, &QToolButton::clicked, this, &BrowserWindow::toggleReader);
    connect(address_, &QLineEdit::returnPressed, this, &BrowserWindow::navigateFromAddressBar);
    connect(completer_, qOverload<const QString &>(&QCompleter::activated), this,
            [this](const QString &) { navigateFromAddressBar(); });
}

void BrowserWindow::setupActions()
{
    QMenu *menu = mainMenu_;
    const auto add = [&](QAction *action) { menu->addAction(action); return action; };
    const auto tab = [this](auto fn) {
        return [this, fn] { if (auto *t = currentTab()) fn(t); };
    };

    add(createAction("Нова вкладка", QKeySequence::AddTab, [this] { openTab(QUrl()); }));
    auto *privateAction = add(createAction("Нове приватне вікно",
        QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N),
        [this] { launchSibling({"--private"}); }));
    auto *torAction = add(createAction("Нове вікно Tor",
        QKeySequence(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_N), [this] {
            launchSibling({"--tor", "--tor-socks=" + options_.socksEndpoint});
        }));
    privateAction->setEnabled(policy_.allowPrivateWindow);
    torAction->setEnabled(policy_.allowTor);
    menu->addSeparator();

    add(createAction("Закладки та історія…", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O),
                     [this] { showLibrary(0); }));
    createAction({}, QKeySequence(Qt::CTRL | Qt::Key_H), [this] { showLibrary(1); });
    add(createAction("Завантаження…", QKeySequence(Qt::CTRL | Qt::Key_J),
                     [this] { showDownloads(); }));
    menu->addSeparator();

    // Compact menu: related items are grouped into submenus (the long flat list did not fit on small screens).
    // Every action belongs to the window, so shortcuts work regardless of the submenu.
    QMenu *pageMenu = menu->addMenu(QStringLiteral("Сторінка"));
    const auto addTo = [&](QMenu *target, QAction *action) { target->addAction(action); return action; };
    addTo(pageMenu, createAction("Знайти на сторінці", QKeySequence::Find, tab([](BrowserTab *t) { t->showFindBar(); })));
    addTo(pageMenu, createAction("Збільшити", QKeySequence(Qt::CTRL | Qt::Key_Equal), tab([](BrowserTab *t) { t->zoomStep(+1); })));
    createAction({}, QKeySequence(Qt::CTRL | Qt::Key_Plus), tab([](BrowserTab *t) { t->zoomStep(+1); }));
    addTo(pageMenu, createAction("Зменшити", QKeySequence(Qt::CTRL | Qt::Key_Minus), tab([](BrowserTab *t) { t->zoomStep(-1); })));
    addTo(pageMenu, createAction("Масштаб 100%", QKeySequence(Qt::CTRL | Qt::Key_0), tab([](BrowserTab *t) { t->resetZoom(); })));
    pageMenu->addSeparator();
    addTo(pageMenu, createAction("Встановити сайт як застосунок…", {}, [this] { installAsApp(); }));
    addTo(pageMenu, createAction("Друк у PDF…", QKeySequence(Qt::CTRL | Qt::Key_P), [this] { printCurrent(); }));
    addTo(pageMenu, createAction("Зберегти сторінку…", QKeySequence::Save, tab([](BrowserTab *t) {
        if (!t->isInternal()) t->page()->triggerAction(QWebEnginePage::SavePage);
    })));
    addTo(pageMenu, createAction("Знімок екрана…", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), [this] { captureScreenshot(); }));
    addTo(pageMenu, createAction("Повний екран", QKeySequence(Qt::Key_F11), [this] { toggleFullScreen(!isFullScreen()); }));
    auto *devTools = addTo(pageMenu, createAction("Інструменти розробника",
        QKeySequence(Qt::Key_F12), tab([](BrowserTab *t) { t->toggleDevTools(); })));
    devTools->setEnabled(policy_.allowDevTools);

    QMenu *toolsMenu = menu->addMenu(QStringLiteral("Інструменти"));
    addTo(toolsMenu, createAction("Центр читання", QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_R), [this] { toggleReadingCenter(); }));
    addTo(toolsMenu, createAction("Режим читання", QKeySequence(Qt::Key_F9), [this] { toggleReader(); }));
    addTo(toolsMenu, createAction("Озвучити сторінку", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_U), [this] { speechPanel_->toggle(currentTab()); }));
    buildVideoMenu(toolsMenu);
    addTo(toolsMenu, createAction("AI-асистент…", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Y), [this] { showAssistant(); }))->setEnabled(!options_.tor);
    addTo(toolsMenu, createAction("Згрупувати вкладки за темою", {}, [this] { autoGroupTabs(); }));
    addTo(toolsMenu, createAction("Пошук по вкладках…", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A), [this] { searchTabs(); }));
    addTo(toolsMenu, createAction("QR-код…", {}, [this] { showQrDialog(); }));

    QMenu *splitMenu = menu->addMenu(QStringLiteral("Розділений екран"));
    addTo(splitMenu, createAction("Розділити / закрити", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_2), [this] { toggleSplitScreen(); }));
    addTo(splitMenu, createAction("Поміняти панелі", {}, [this] { if (currentTab()) currentTab()->swapSplitPanes(); }));
    addTo(splitMenu, createAction("Горизонтально/вертикально", {}, [this] { if (currentTab()) currentTab()->toggleSplitOrientation(); }));
    addTo(splitMenu, createAction("Рівні частини", {}, [this] { if (currentTab()) currentTab()->resetSplitRatio(); }));

    QMenu *dataMenu = menu->addMenu(QStringLiteral("Дані та синхронізація"));
    addTo(dataMenu, createAction("Робочі простори…", QKeySequence(), [this] { showWorkspacesMenu(); }));
    addTo(dataMenu, createAction("Зберегти сесію у файл…", {}, [this] { saveSessionToFile(); }));
    addTo(dataMenu, createAction("Відкрити сесію з файлу…", {}, [this] { openSessionFromFile(); }));
    addTo(dataMenu, createAction("Хмарна синхронізація…", QKeySequence(), [this] { showSyncDialog(); }))->setEnabled(syncService_ != nullptr);
    addTo(dataMenu, createAction("Зберегти офлайн", {}, tab([this](BrowserTab *t) { saveOffline(t, false); })));
    addTo(dataMenu, createAction("Офлайн-сторінки…", {}, [this] { showOfflineMenu(); }));
    vaultAction_ = addTo(dataMenu, createAction("Паролі…", {}, [this] { showPasswordVault(); }));
    vaultAction_->setEnabled(policy_.allowPasswordVault && PasswordVault::isSupported());
    if (!PasswordVault::isSupported()) {
        vaultAction_->setToolTip(QStringLiteral("Доступно лише у Windows"));
    }

    QMenu *privacyMenu = menu->addMenu(QStringLiteral("Приватність і захист"));
    addTo(privacyMenu, createAction("Панель приватності…", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), [this] { showPrivacyDashboard(); }));
    addTo(privacyMenu, createAction("Захист (Privacy Shield)…", {}, [this] { showPrivacyShield(); }));
    addTo(privacyMenu, createAction("Дозволи сайтів…", {}, [this] { openPermissions(); }));
    addTo(privacyMenu, createAction("Cookie та дані сайтів…", {}, [this] { openCookies(); }));
    auto *filters = addTo(privacyMenu, createAction("Імпорт списку блокування…", {}, [this] { importFilterList(); }));
    filters->setEnabled(policy_.allowFilterImport);
    forgetAction_ = addTo(privacyMenu, createAction("Забувати дані цього сайту після закриття вкладок", {}, [this] { toggleForgetCurrentSite(); }));
    forgetAction_->setCheckable(true);
    forgetAction_->setEnabled(!options_.isEphemeral());  // private windows keep nothing anyway
    connect(privacyMenu, &QMenu::aboutToShow, this, [this] {
        BrowserTab *tab = currentTab();
        const bool usable = tab && !options_.isEphemeral() && !privacy::ForgetSites::siteOfUrl(tab->url()).isEmpty();
        forgetAction_->setEnabled(usable);
        forgetAction_->setChecked(usable && forgetSites_.containsUrl(tab->url()));
    });
    addTo(privacyMenu, createAction("Імпорт списку шкідливих сайтів…", {}, [this] { importMaliciousList(); }));
    addTo(privacyMenu, createAction("Очистити дані перегляду…", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Delete), [this] {
        const auto answer = QMessageBox::question(this, "DMU", "Видалити cookies, кеш та історію?",
                                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes) clearBrowsingData();
    }));
    menu->addSeparator();

    add(createAction("Оформлення…", {}, [this] { openAppearance(); }));
    add(createAction("Розширення…", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), [this] { showExtensions(); }));
    add(createAction("Інший профіль…", {}, [this] { switchProfile(); }))
        ->setEnabled(!options_.isEphemeral());
    add(createAction("Налаштування…", QKeySequence(Qt::CTRL | Qt::Key_Comma), [this] { openSettings(); }));
    add(createAction("Про DMU", {}, [this] { showAbout(); }));

    // Shortcut-only actions.
    createAction({}, QKeySequence(Qt::CTRL | Qt::Key_W), [this] { closeTab(tabs_->currentIndex()); });
    createAction({}, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T), [this] { reopenClosedTab(); });
    createAction({}, QKeySequence(Qt::CTRL | Qt::Key_Tab), [this] { selectTabOffset(1); });
    createAction({}, QKeySequence(Qt::CTRL | Qt::Key_PageDown), [this] { selectTabOffset(1); });
    createAction({}, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), [this] { selectTabOffset(-1); });
    createAction({}, QKeySequence(Qt::CTRL | Qt::Key_PageUp), [this] { selectTabOffset(-1); });
    for (int i = 1; i <= 9; ++i) {
        createAction({}, QKeySequence(Qt::CTRL | static_cast<Qt::Key>(Qt::Key_0 + i)), [this, i] {
            tabs_->setCurrentIndex(i == 9 ? tabs_->count() - 1 : qMin(i - 1, tabs_->count() - 1));
        });
    }
    const auto focusAddress = [this] { address_->setFocus(); address_->selectAll(); };
    createAction({}, QKeySequence(Qt::CTRL | Qt::Key_L), focusAddress);
    createAction({}, QKeySequence(Qt::Key_F6), focusAddress);
    createAction({}, QKeySequence(Qt::ALT | Qt::Key_D), focusAddress);
    createAction({}, QKeySequence(Qt::Key_F5), tab([](BrowserTab *t) { t->view()->reload(); }));
    createAction({}, QKeySequence(Qt::CTRL | Qt::Key_R), tab([](BrowserTab *t) { t->view()->reload(); }));
    createAction({}, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R), tab([](BrowserTab *t) {
        t->page()->triggerAction(QWebEnginePage::ReloadAndBypassCache);
    }));
    createAction({}, QKeySequence(Qt::ALT | Qt::Key_Left), tab([](BrowserTab *t) { t->view()->back(); }));
    createAction({}, QKeySequence(Qt::ALT | Qt::Key_Right), tab([](BrowserTab *t) { t->view()->forward(); }));
    createAction({}, QKeySequence(Qt::ALT | Qt::Key_Home), [this] { goHome(currentTab()); });
    createAction({}, QKeySequence(Qt::CTRL | Qt::Key_D), [this] { toggleBookmark(); });
    createAction({}, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I), tab([this](BrowserTab *t) {
        if (policy_.allowDevTools) t->toggleDevTools();
    }));
}

void BrowserWindow::setupStatusBar()
{
    blockedLabel_ = new QLabel(this);
    statusBar()->addPermanentWidget(blockedLabel_);

    QString mode = QStringLiteral("DMU Standard");
    if (options_.tor) mode = QStringLiteral("DMU Tor · proxy %1").arg(options_.socksEndpoint);
    else if (options_.privateMode) mode = QStringLiteral("DMU Private");
    else mode += QStringLiteral(" · профіль: ") + options_.profile;
    statusBar()->addPermanentWidget(new QLabel(mode, this));

    statsTimer_.setInterval(1000);
    connect(&statsTimer_, &QTimer::timeout, this, [this] {
        blockedLabel_->setText(QStringLiteral("Заблоковано: %1").arg(filter_->blockedRequestCount()));
    });
    statsTimer_.start();
}

// ---------------------------------------------------------------- tabs

BrowserTab *BrowserWindow::currentTab() const { return tabAt(tabs_->currentIndex()); }

BrowserTab *BrowserWindow::tabAt(int index) const
{
    return qobject_cast<BrowserTab *>(tabs_->widget(index));
}

BrowserTab *BrowserWindow::openTab(const QUrl &url, bool background, bool startPage)
{
    if (tabs_->count() >= MaximumTabs) {
        statusBar()->showMessage(QStringLiteral("Досягнуто ліміт вкладок."), StatusTimeoutMs);
        return nullptr;
    }

    TabServices services;
    services.profile = profile_;
    services.policy = &policy_;
    services.prompter = prompter_;
    services.stats = privacyStats_;
    services.cosmetic = &cosmetic_;
    services.safety = &safety_;
    services.appUrl = options_.appUrl;
    services.devToolsAllowed = policy_.allowDevTools;
    services.windowFactory = [this](QWebEnginePage::WebWindowType type) -> QWebEnginePage * {
        BrowserTab *tab = openTab(QUrl(), type == QWebEnginePage::WebBrowserBackgroundTab, false);
        return tab ? tab->page() : nullptr;
    };

    auto *tab = new BrowserTab(services, tabs_);
    tab->setAddressResolver([this](const QString &text) { return url::fromUserInput(text, settings_.searchEngine); });
    connect(tab, &BrowserTab::splitStateChanged, this, [this, tab](bool open) {
        if (tab == currentTab()) splitButton_->setChecked(open);
    });
    wireTab(tab);
    const int index = tabs_->addTab(tab, tabLabel({}));
    if (!background) tabs_->setCurrentIndex(index);

    if (url.isValid() && !url.isEmpty()) tab->load(url);
    else if (startPage) goHome(tab);

    if (!background && url.isEmpty() && startPage) {
        address_->setFocus();
    }
    scheduleSessionSave();
    return tab;
}

void BrowserWindow::wireTab(BrowserTab *tab)
{
    connect(tab, &BrowserTab::titleChanged, this, [this, tab](const QString &title) {
        const int index = tabs_->indexOf(tab);
        if (index >= 0) {
            refreshTabLabel(tab);
            tabs_->setTabToolTip(index, title);
        }
        if (recordHistory_ && !tab->isInternal()) history_->updateTitle(tab->url(), title);
        if (tab == currentTab()) updateWindowTitle();
    });
    connect(tab, &BrowserTab::searchRequested, this, [this](const QString &text) {
        openTab(url::searchUrl(text, settings_.searchEngine));
    });
    connect(tab, &BrowserTab::translateRequested, this,
            [this, tab] { translateTab(tab, settings_.translateTarget); });
    connect(tab->page(), &QWebEnginePage::loadFinished, this, [this, tab](bool ok) {
        if (ok) offerTranslation(tab);
        if (tab == currentTab()) refreshTranslateBar();
        onTabLoadFinished(tab, ok);
        if (tab == currentTab()) refreshReadingCenter();
    });
    connect(tab->view(), &QWebEngineView::loadStarted, this, [this, tab] {
        if (tab == currentTab()) { refreshTranslateBar(); updateReaderButton(); }
    });
    connect(tab, &BrowserTab::httpsLoadFailed, this,
            [this, tab](const QUrl &failed) { offerHttpFallback(tab, failed); });
    connect(tab, &BrowserTab::zoomChanged, this, [this, tab](double factor) {
        if (!tab->isInternal()) zoom_->setZoom(tab->url().host(), factor);
    });
    connect(tab, &BrowserTab::urlChanged, this, [this, tab](const QUrl &) {
        if (!tab->isInternal()) {
            const double stored = zoom_->zoomFor(tab->url().host());
            if (qAbs(tab->view()->zoomFactor() - stored) > 0.001) tab->view()->setZoomFactor(stored);
        }
        if (tab == currentTab()) {
            updateAddress();
            updateBookmarkButton();
        }
        scheduleSessionSave();
    });
    connect(tab, &BrowserTab::iconChanged, this, [this, tab](const QIcon &icon) {
        const int index = tabs_->indexOf(tab);
        if (index >= 0) tabs_->setTabIcon(index, icon);
    });
    connect(tab, &BrowserTab::loadStateChanged, this, [this, tab](bool loading) {
        if (tab != currentTab()) return;
        reloadButton_->setText(loading ? QStringLiteral("✕") : QStringLiteral("↻"));
        reloadButton_->setToolTip(loading ? QStringLiteral("Зупинити") : QStringLiteral("Оновити (F5)"));
    });
    connect(tab, &BrowserTab::navigationStateChanged, this, [this, tab] {
        if (tab == currentTab()) updateNavigationButtons();
    });
    connect(tab, &BrowserTab::pageVisited, this, [this](const QUrl &url, const QString &title) {
        if (recordHistory_) history_->upsert(url, title);
    });
    connect(tab, &BrowserTab::statusMessage, this, [this](const QString &text) {
        statusBar()->showMessage(text, StatusTimeoutMs);
    });
    connect(tab, &BrowserTab::fullScreenToggled, this, &BrowserWindow::toggleFullScreen);
}

void BrowserWindow::closeTab(int index)
{
    BrowserTab *tab = tabAt(index);
    if (!tab) return;

    if (tabs_->count() == 1) {
        close();
        return;
    }
    if (!tab->isInternal() && tab->url().isValid() && !options_.isEphemeral()) {
        closedTabs_.prepend(tab->url().toString(QUrl::FullyEncoded));
        while (closedTabs_.size() > MaximumClosedTabs) closedTabs_.removeLast();
    }
    const QString closedSite = forgetSites_.containsUrl(tab->url()) ? privacy::ForgetSites::siteOfUrl(tab->url()) : QString();
    tabs_->removeTab(index);
    if (closedSite.isEmpty()) {
        tab->deleteLater();  // destroys the page, stopping scripts and media
    } else {
        // a forgotten site: the page erases its own storage first, then it is destroyed and the cookies are removed
        tab->page()->runJavaScript(privacy::storageWipeScript());
        QTimer::singleShot(400, tab, &QObject::deleteLater);
        QTimer::singleShot(450, this, [this, closedSite] { forgetClosedSite(closedSite); });
    }
    scheduleSessionSave();
}

void BrowserWindow::toggleReadingCenter()
{
    readingCenter_->setVisible(!readingCenter_->isVisible());
    refreshReadingCenter();
}

// Brings the reading panel in line with the current page: reader state, offline copy, reading/listening time.
void BrowserWindow::refreshReadingCenter()
{
    if (!readingCenter_ || !readingCenter_->isVisible()) return;
    BrowserTab *tab = currentTab();
    if (!tab) return;
    const QUrl page = tab->isReader() ? tab->readerOrigin() : tab->url();
    readingCenter_->setReaderActive(tab->isReader());
    readingCenter_->setListenAvailable(speechPanel_->isAvailable());
    readingCenter_->setAiAvailable(!options_.tor);
    readingCenter_->setOfflineSaved(tabs::OfflineCatalog::isSavable(page.toString()) && offline_.findByUrl(page.toString()).has_value());

    const QString key = page.toString(QUrl::RemoveFragment);
    const auto show = [this](int characters) {
        if (characters <= 0) {
            readingCenter_->setInfo(QStringLiteral("Схоже, це не стаття: час читання невідомий"));
            return;
        }
        const reading::ReadingStats stats = reading::statsFromCharacters(characters, settings_.speechRate / 100.0);
        readingCenter_->setInfo(QStringLiteral("≈ %1 слів · читати %2 · слухати %3")
                                    .arg(stats.words).arg(reading::formatMinutes(stats.readMinutes), reading::formatMinutes(stats.listenMinutes)));
    };
    if (articleCharacters_.contains(key)) {
        show(articleCharacters_.value(key));
        return;
    }
    const QString scheme = page.scheme().toLower();
    if (tab->isReader() || tab->isInternal() || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))) {
        readingCenter_->setInfo({});
        return;
    }
    readingCenter_->setInfo(QStringLiteral("Рахую час читання…"));
    QPointer<BrowserTab> guard(tab);
    tab->page()->runJavaScript(reader::extractScript(), QWebEngineScript::ApplicationWorld,
        [this, guard, key, show](const QVariant &value) {
            QString error;
            const auto article = reader::parseArticle(value.toString(), &error);
            if (articleCharacters_.size() > 200) articleCharacters_.clear();
            articleCharacters_.insert(key, article ? article->characters : -1);
            if (guard && guard == currentTab()) show(articleCharacters_.value(key));
        });
}

void BrowserWindow::toggleForgetCurrentSite()
{
    BrowserTab *tab = currentTab();
    bool forgotten = false;
    if (!tab || !forgetSites_.toggleUrl(tab->url(), &forgotten)) return;
    forgetSites_.saveToFile(dataRoot_ + QStringLiteral("/forget_sites.json"));
    const QString site = privacy::ForgetSites::siteOfUrl(tab->url());
    statusBar()->showMessage(forgotten
        ? QStringLiteral("Дані сайту %1 буде видалено після закриття його вкладок").arg(site)
        : QStringLiteral("Дані сайту %1 більше не видаляються автоматично").arg(site), StatusTimeoutMs);
}

// Removes the cookies of a forgotten site, unless another tab of the same site is still open.
void BrowserWindow::forgetClosedSite(const QString &site)
{
    if (closing_ || !cookies_ || !forgetSites_.contains(site)) return;
    for (int i = 0; i < tabs_->count(); ++i) {
        BrowserTab *other = tabAt(i);
        if (other && privacy::ForgetSites::siteOfUrl(other->url()) == site) return;
    }
    const int removed = cookies_->removeSite(site);
    statusBar()->showMessage(QStringLiteral("Дані сайту %1 видалено (cookie: %2)").arg(site).arg(removed), StatusTimeoutMs);
}

void BrowserWindow::setupTranslateBar(QWidget *parent)
{
    translateBar_ = new QFrame(parent);
    translateBar_->setFrameShape(QFrame::StyledPanel);
    translateBar_->hide();
    auto *row = new QHBoxLayout(translateBar_);
    row->setContentsMargins(10, 4, 10, 4);
    translateLabel_ = new QLabel(translateBar_);
    translateAction_ = new QPushButton(translateBar_);
    translateNever_ = new QPushButton(QStringLiteral("Не пропонувати для цього сайту"), translateBar_);
    auto *close = new QToolButton(translateBar_);
    close->setText(QStringLiteral("✕"));
    close->setAutoRaise(true);
    row->addWidget(translateLabel_, 1);
    row->addWidget(translateAction_);
    row->addWidget(translateNever_);
    row->addWidget(close);

    connect(translateAction_, &QPushButton::clicked, this, [this] {
        BrowserTab *tab = currentTab();
        if (!tab) return;
        switch (tab->translationState()) {
        case BrowserTab::TranslationState::Working: break;
        case BrowserTab::TranslationState::Done: showOriginal(tab); break;
        case BrowserTab::TranslationState::Failed:
            translateTab(tab, tab->translationTarget().isEmpty() ? settings_.translateTarget
                                                                 : tab->translationTarget());
            break;
        case BrowserTab::TranslationState::Idle: translateTab(tab, settings_.translateTarget); break;
        }
    });
    connect(translateNever_, &QPushButton::clicked, this, [this] {
        if (BrowserTab *tab = currentTab()) translateNeverHosts_.append(tab->url().host().toLower());
        offerTab_.clear();
        refreshTranslateBar();
    });
    connect(close, &QToolButton::clicked, this, [this] {
        offerTab_.clear();
        translateBar_->hide();
    });
}

QNetworkAccessManager *BrowserWindow::translateNetwork()
{
    if (!translateNetwork_) {
        translateNetwork_ = new QNetworkAccessManager(this);
        QString host;
        quint16 port = 0;
        if (options_.tor && splitSocksEndpoint(options_.socksEndpoint, &host, &port)) {
            // Tor window: the translation traffic must also go through Tor.
            QNetworkProxy proxy(QNetworkProxy::Socks5Proxy, host, port);
            proxy.setCapabilities(QNetworkProxy::HostNameLookupCapability | QNetworkProxy::TunnelingCapability);
            translateNetwork_->setProxy(proxy);
        }
    }
    return translateNetwork_;
}

void BrowserWindow::translateTab(BrowserTab *tab, const QString &language)
{
    using State = BrowserTab::TranslationState;
    if (!tab || tab->isInternal() || tab->translationState() == State::Working) return;
    const QString scheme = tab->url().scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
        statusBar()->showMessage(QStringLiteral("Переклад доступний лише для веб-сторінок http(s)."), 6000);
        return;
    }

    const QUrl pageUrl = tab->url();
    tab->setTranslation(State::Working, language);
    offerTab_.clear();
    refreshTranslateBar();

    QPointer<BrowserTab> guard(tab);
    const auto fail = [this, guard, language](const QString &reason) {
        if (!guard) return;
        guard->setTranslation(State::Failed, language, {}, reason);
        if (guard == currentTab()) refreshTranslateBar();
    };

    tab->page()->runJavaScript(translate::collectScript(), QWebEngineScript::ApplicationWorld,
        [this, guard, language, pageUrl, fail](const QVariant &value) {
            if (!guard || guard->url() != pageUrl) return;  // the user navigated away
            const QJsonObject object = QJsonDocument::fromJson(value.toString().toUtf8()).object();
            QStringList texts;
            for (const QJsonValue &item : object.value("texts").toArray()) texts << item.toString();
            const QString title = object.value("title").toString();
            const bool hasTitle = !title.trimmed().isEmpty();
            if (hasTitle) texts << title;
            if (texts.isEmpty()) {
                fail(QStringLiteral("На сторінці немає тексту для перекладу."));
                return;
            }

            auto *translator = new TextTranslator(translateNetwork(), this);
            connect(translator, &TextTranslator::failed, this, [translator, fail](const QString &reason) {
                translator->deleteLater();
                fail(reason);
            });
            connect(translator, &TextTranslator::finished, this,
                [this, translator, guard, language, pageUrl, hasTitle, fail](const QStringList &out, const QString &source) {
                    translator->deleteLater();
                    if (!guard || guard->url() != pageUrl
                        || guard->translationState() != State::Working) {
                        return;
                    }
                    QStringList nodes = out;
                    const QString newTitle = hasTitle ? nodes.takeLast() : QString();
                    guard->page()->runJavaScript(translate::applyScript(nodes, newTitle),
                        QWebEngineScript::ApplicationWorld,
                        [this, guard, language, source, fail](const QVariant &applied) {
                            if (!guard) return;
                            if (applied.toInt() <= 0) {
                                fail(QStringLiteral("Не вдалося застосувати переклад до сторінки."));
                                return;
                            }
                            guard->setTranslation(State::Done, language, source);
                            if (guard == currentTab()) refreshTranslateBar();
                        });
                });
            translator->start(texts, language);
        });
}

void BrowserWindow::showOriginal(BrowserTab *tab)
{
    if (!tab) return;
    QPointer<BrowserTab> guard(tab);
    tab->page()->runJavaScript(translate::restoreScript(), QWebEngineScript::ApplicationWorld,
        [this, guard](const QVariant &) {
            if (!guard) return;
            guard->setTranslation(BrowserTab::TranslationState::Idle);
            if (guard == currentTab()) refreshTranslateBar();
        });
}

void BrowserWindow::refreshTranslateBar()
{
    using State = BrowserTab::TranslationState;
    BrowserTab *tab = currentTab();
    if (!tab || tab->isInternal()) {
        translateBar_->hide();
        return;
    }
    const QString target = translate::languageName(
        tab->translationTarget().isEmpty() ? settings_.translateTarget : tab->translationTarget());

    switch (tab->translationState()) {
    case State::Working:
        translateLabel_->setText(QStringLiteral("Переклад на «%1»…").arg(target));
        translateAction_->hide();
        translateNever_->hide();
        translateBar_->show();
        return;
    case State::Done: {
        const QString source = tab->translationSource().isEmpty()
            ? QString() : QStringLiteral(" з «%1»").arg(translate::languageName(tab->translationSource()));
        translateLabel_->setText(QStringLiteral("Сторінку перекладено%1 на «%2» (Google Translate).").arg(source, target));
        translateAction_->setText(QStringLiteral("Показати оригінал"));
        translateAction_->show();
        translateNever_->hide();
        translateBar_->show();
        return;
    }
    case State::Failed:
        translateLabel_->setText(QStringLiteral("Не вдалося перекласти: %1").arg(tab->translationError()));
        translateAction_->setText(QStringLiteral("Спробувати ще"));
        translateAction_->show();
        translateNever_->hide();
        translateBar_->show();
        return;
    case State::Idle:
        break;
    }
    if (offerTab_ == tab && offerPageUrl_ == tab->url()) {
        translateLabel_->setText(QStringLiteral("Мова сторінки: «%1». Перекласти на «%2»? Текст сторінки буде надіслано в Google Translate.")
                                     .arg(translate::languageName(translate::primaryLanguage(offerLanguage_)), target));
        translateAction_->setText(QStringLiteral("Перекласти"));
        translateAction_->show();
        translateNever_->show();
        translateBar_->show();
        return;
    }
    translateBar_->hide();
}

void BrowserWindow::offerTranslation(BrowserTab *tab)
{
    if (!tab || !settings_.translateOffer || options_.tor || tab->isInternal()
        || tab->translationState() != BrowserTab::TranslationState::Idle) {
        return;
    }
    const QUrl pageUrl = tab->url();
    const QString scheme = pageUrl.scheme().toLower();
    if ((scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        || translateNeverHosts_.contains(pageUrl.host().toLower())) {
        return;
    }
    QPointer<BrowserTab> guard(tab);
    tab->page()->runJavaScript(
        QStringLiteral("(document.documentElement.getAttribute('lang') || '')"),
        QWebEngineScript::ApplicationWorld,
        [this, guard, pageUrl](const QVariant &value) {
            if (!guard || guard->url() != pageUrl) return;
            const QString language = value.toString();
            if (!translate::needsTranslation(language, settings_.translateTarget)) return;
            offerTab_ = guard;
            offerPageUrl_ = pageUrl;
            offerLanguage_ = language;
            if (guard == currentTab()) refreshTranslateBar();
        });
}

void BrowserWindow::offerHttpFallback(BrowserTab *tab, const QUrl &failed)
{
    // Enterprise policy that forces HTTPS-only cannot be bypassed by the user.
    if (!settings_.httpsOnly || policy_.httpsOnly.has_value()) return;
    const QString host = failed.host().toLower();
    if (host.isEmpty() || httpAskedHosts_.contains(host)) return;
    httpAskedHosts_.append(host);

    auto *box = new QMessageBox(QMessageBox::Warning, QStringLiteral("Лише HTTPS"),
        QStringLiteral("Не вдалося відкрити %1 через HTTPS (сайт може не підтримувати "
                       "шифрування або немає з'єднання).\n\nВідкрити через незахищений HTTP "
                       "лише для цього сеансу?").arg(host.toHtmlEscaped()),
        QMessageBox::Yes | QMessageBox::No, this);
    box->setDefaultButton(QMessageBox::No);
    box->setAttribute(Qt::WA_DeleteOnClose);
    QPointer<BrowserTab> guard(tab);
    connect(box, &QMessageBox::finished, this, [this, guard, failed, host](int result) {
        if (result != QMessageBox::Yes || !guard) return;
        sessionHttpHosts_.append(host);
        applySettings();
        QUrl insecure = failed;
        insecure.setScheme(QStringLiteral("http"));
        guard->view()->load(insecure);
    });
    box->open();
}

void BrowserWindow::showTabMenu(int index, const QPoint &globalPos)
{
    BrowserTab *tab = tabAt(index);
    if (!tab) return;

    QMenu menu(this);
    menu.addAction(QStringLiteral("Оновити"), this, [tab] { tab->view()->reload(); });
    menu.addAction(QStringLiteral("Дублювати"), this, [this, tab] {
        if (!tab->isInternal()) openTab(tab->url());
    })->setEnabled(!tab->isInternal());
    menu.addAction(tab->isPinned() ? QStringLiteral("Відкріпити вкладку") : QStringLiteral("Закріпити вкладку"),
                   this, [this, tab] { setTabPinned(tab, !tab->isPinned()); });
    QAction *mute = menu.addAction(QStringLiteral("Вимкнути звук"));
    mute->setCheckable(true);
    mute->setChecked(tab->page()->isAudioMuted());
    connect(mute, &QAction::toggled, tab, [tab](bool on) { tab->page()->setAudioMuted(on); });
    menu.addAction(QStringLiteral("Копіювати адресу"), this, [tab] {
        QGuiApplication::clipboard()->setText(tab->url().toString(QUrl::FullyEncoded));
    })->setEnabled(!tab->isInternal());
    addGroupMenu(&menu, tab);
    menu.addSeparator();
    menu.addAction(QStringLiteral("Закрити"), this, [this, tab] { closeTab(tabs_->indexOf(tab)); });
    menu.addAction(QStringLiteral("Закрити інші"), this, [this, tab] {
        for (int i = tabs_->count() - 1; i >= 0; --i) {
            if (tabAt(i) != tab) closeTab(i);
        }
    })->setEnabled(tabs_->count() > 1);
    menu.addAction(QStringLiteral("Закрити праворуч"), this, [this, tab] {
        for (int i = tabs_->count() - 1; i > tabs_->indexOf(tab); --i) closeTab(i);
    })->setEnabled(index < tabs_->count() - 1);
    menu.exec(globalPos);
}

void BrowserWindow::reopenClosedTab()
{
    if (closedTabs_.isEmpty()) return;
    openTab(QUrl(closedTabs_.takeFirst()));
}

void BrowserWindow::selectTabOffset(int offset)
{
    const int count = tabs_->count();
    if (count > 1) tabs_->setCurrentIndex((tabs_->currentIndex() + offset + count) % count);
}

void BrowserWindow::showStartPage(BrowserTab *tab)
{
    StartPageModel model;
    model.searchTemplate = settings_.searchEngine;
    if (options_.tor) model.modeLabel = QStringLiteral("Tor · %1").arg(options_.socksEndpoint);
    else if (options_.privateMode) model.modeLabel = QStringLiteral("Приватний режим");

    for (const UrlRecord &record : bookmarks_->records()) {
        if (model.shortcuts.size() >= StartShortcuts) break;
        model.shortcuts.append({record.title, record.url});
    }
    model.explicitScheme = settings_.themeMode != QLatin1String("system");
    model.dark = theme::effectiveDark(settings_.themeMode);
    model.accent = theme::effectiveAccent(settings_).name();
    model.backgroundDataUrl = theme::startBackgroundDataUrl(settings_);
    if (theme::isAnimatedBackground(settings_.startBackground)) model.animation = settings_.startBackground;
    model.backgroundLight = settings_.startBackground != QLatin1String("custom")
        && theme::isLightBackground(settings_.startBackground);
    model.backgroundDim = settings_.backgroundDim;
    model.backgroundFit = settings_.backgroundFit;
    model.backgroundZoom = settings_.backgroundZoom;
    model.backgroundPosX = settings_.backgroundPosX;
    model.backgroundPosY = settings_.backgroundPosY;
    model.backgroundBlur = settings_.backgroundBlur;
    tab->showInternalHtml(buildStartPageHtml(model));
}

void BrowserWindow::goHome(BrowserTab *tab)
{
    if (!tab) return;
    if (!settings_.homepage.isEmpty()) tab->load(QUrl(settings_.homepage));
    else showStartPage(tab);
}

void BrowserWindow::startInitialTabs()
{
    loadTabOrganizer();
    if (!options_.urls.isEmpty()) {
        for (const QUrl &url : options_.urls) openTab(url);
        return;
    }
    if (settings_.restoreSession && !options_.isEphemeral()) {
        int current = 0;
        QStringList pinned;
        const QStringList urls = loadSession(&current, &pinned);
        for (const QString &entry : urls) {
            // Restored tabs load only when they are shown for the first time.
            if (BrowserTab *tab = openTab(QUrl(), true, false)) {
                tab->setDeferredUrl(QUrl(entry));
                if (pinned.removeOne(entry)) tab->setPinned(true);
                refreshTabLabel(tab);
            }
        }
        if (!urls.isEmpty()) {
            restoreGroupAssignments();
            tabs_->setCurrentIndex(qBound(0, current, static_cast<int>(tabs_->count()) - 1));
            activateCurrentTab();
            return;
        }
    }
    openTab(QUrl());
}

// ---------------------------------------------------------------- ui state

void BrowserWindow::navigateFromAddressBar()
{
    BrowserTab *tab = currentTab();
    if (!tab) return;
    const QUrl target = url::fromUserInput(address_->text(), settings_.searchEngine);
    if (target.isEmpty()) return;
    tab->load(target);
    tab->view()->setFocus();
}

void BrowserWindow::updateAddress()
{
    BrowserTab *tab = currentTab();
    if (!tab) return;

    if (!address_->hasFocus()) address_->setText(url::displayText(tab->url()));

    QString text;
    QString color;
    switch (url::securityLevel(tab->url())) {
    case url::SecurityLevel::Internal: text = QStringLiteral("DMU"); color = "#6b7280"; break;
    case url::SecurityLevel::Secure: text = QStringLiteral("HTTPS"); color = "#15803d"; break;
    case url::SecurityLevel::Local: text = QStringLiteral("ЛОКАЛЬНО"); color = "#b45309"; break;
    case url::SecurityLevel::NotSecure: text = QStringLiteral("НЕЗАХИЩЕНО"); color = "#b91c1c"; break;
    }
    if (options_.tor) text.prepend(QStringLiteral("TOR · "));
    securityLabel_->setText(text);
    securityLabel_->setStyleSheet(QStringLiteral("color:%1;font-weight:600;font-size:11px").arg(color));
}

void BrowserWindow::updateNavigationButtons()
{
    BrowserTab *tab = currentTab();
    backButton_->setEnabled(tab && tab->view()->history()->canGoBack());
    forwardButton_->setEnabled(tab && tab->view()->history()->canGoForward());
}

void BrowserWindow::updateBookmarkButton()
{
    BrowserTab *tab = currentTab();
    const bool marked = tab && !tab->isInternal() && bookmarks_->contains(tab->url());
    bookmarkButton_->setText(marked ? QStringLiteral("★") : QStringLiteral("☆"));
}

void BrowserWindow::updateWindowTitle()
{
    BrowserTab *tab = currentTab();
    const QString title = tab ? tab->title() : QString();
    if (options_.isApp()) {
        setWindowTitle(title.isEmpty() ? options_.appUrl.host() : title);
        return;
    }
    setWindowTitle(title.isEmpty() ? QStringLiteral("DMU Browser")
                                   : title + QStringLiteral(" — DMU"));
}

void BrowserWindow::updateCompleter()
{
    static constexpr qsizetype Limit = 400;
    QStringList urls;
    for (const auto *store : {bookmarks_, history_}) {
        for (const UrlRecord &record : store->records()) {
            if (urls.size() >= Limit) break;
            const QString text = record.url.toDisplayString();
            if (!urls.contains(text)) urls.append(text);
        }
    }
    completions_->setStringList(urls);
}

void BrowserWindow::toggleFullScreen(bool on)
{
    if (on == isFullScreen()) return;
    toolbar_->setVisible(!on);
    statusBar()->setVisible(!on);
    tabs_->tabBar()->setVisible(!on);
    on ? showFullScreen() : showNormal();
}

// ---------------------------------------------------------------- actions

void BrowserWindow::toggleBookmark()
{
    BrowserTab *tab = currentTab();
    if (!tab || tab->isInternal()) return;
    if (bookmarks_->contains(tab->url())) bookmarks_->remove(tab->url());
    else bookmarks_->upsert(tab->url(), tab->title());
}

void BrowserWindow::showLibrary(int tabIndex)
{
    LibraryDialog dialog(bookmarks_, history_, tabIndex, this);
    connect(&dialog, &LibraryDialog::historyCleared, this, [this] {
        if (syncService_) syncService_->markHistoryCleared(QDateTime::currentMSecsSinceEpoch());
    });
    connect(&dialog, &LibraryDialog::historyPeriodCleared, this, [this](qint64 from, qint64 to) {
        if (syncService_) syncService_->markHistoryRangeCleared(from, to, QDateTime::currentMSecsSinceEpoch());
    });
    connect(&dialog, &LibraryDialog::openRequested, this, [this, &dialog](const QUrl &url) {
        openTab(url);
        dialog.accept();
    });
    dialog.exec();
}

void BrowserWindow::showDownloads()
{
    if (!downloadsDialog_) downloadsDialog_ = new DownloadsDialog(downloads_, this);
    downloadsDialog_->show();
    downloadsDialog_->raise();
}

void BrowserWindow::showPasswordVault()
{
    if (!policy_.allowPasswordVault) return;
    if (!vault_) {
        vault_ = new PasswordVault(dataRoot_ + QStringLiteral("/password-vault.dat"), this);
    }
    if (vault_->unlock()) {
        vault_->exec();
        vault_->lock();
    }
}

void BrowserWindow::importFilterList()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Імпорт списку блокування"), {},
        QStringLiteral("Списки фільтрів (*.txt *.list);;Усі файли (*.*)"));
    if (path.isEmpty()) return;

    QMessageBox choice(QMessageBox::Question, QStringLiteral("DMU Filters"),
                       QStringLiteral("Додати домени до поточного списку чи замінити його?"),
                       QMessageBox::NoButton, this);
    QAbstractButton *merge = choice.addButton(QStringLiteral("Додати"), QMessageBox::AcceptRole);
    QAbstractButton *replace = choice.addButton(QStringLiteral("Замінити"), QMessageBox::DestructiveRole);
    choice.addButton(QMessageBox::Cancel);
    choice.exec();
    if (choice.clickedButton() != merge && choice.clickedButton() != replace) return;

    const auto mode = choice.clickedButton() == merge
        ? FilterInterceptor::ImportMode::Merge : FilterInterceptor::ImportMode::Replace;

    // One file may hold domains (||host^), element-hiding rules (##) or both. Hiding rules are parsed first into a
    // separate set, so a failed import changes nothing.
    privacy::CosmeticFilters parsed;
    QFile listFile(path);
    if (listFile.open(QIODevice::ReadOnly) && listFile.size() <= 8 * 1024 * 1024) {
        parsed.addList(QString::fromUtf8(listFile.readAll()));
    }
    QString error;
    const bool hostsImported = filter_->importList(path, mode, &error);
    if (!hostsImported && parsed.ruleCount() == 0) {
        QMessageBox::warning(this, QStringLiteral("DMU Filters"),
                             QStringLiteral("Список не імпортовано: ") + error);
        return;
    }
    if (parsed.ruleCount() > 0) {
        if (mode == FilterInterceptor::ImportMode::Replace) cosmetic_.clear();
        cosmetic_.addList(parsed.toText());
        if (!options_.isEphemeral()) cosmetic_.saveToFile(dataRoot_ + QStringLiteral("/filters/cosmetic.txt"));
    }
    statusBar()->showMessage(QStringLiteral("Фільтр оновлено: %1 доменів, %2 правил приховування реклами")
                                 .arg(filter_->blockedHostCount()).arg(cosmetic_.ruleCount()), StatusTimeoutMs);
}

// Creates a shortcut that opens the current site as an application (own window, own profile).
void BrowserWindow::installAsApp()
{
    BrowserTab *tab = currentTab();
    const QUrl url = tab ? (tab->isReader() ? tab->readerOrigin() : tab->url()) : QUrl();
    if (!webapp::isInstallable(url)) {
        QMessageBox::information(this, QStringLiteral("DMU"), QStringLiteral("Застосунком можна зробити лише вебсторінку."));
        return;
    }
    bool ok = false;
    const QString title = tab->title().isEmpty() ? url.host() : tab->title();
    const QString name = webapp::sanitizeFileName(QInputDialog::getText(
        this, QStringLiteral("Встановити як застосунок"), QStringLiteral("Назва застосунку:"), QLineEdit::Normal,
        title.left(60), &ok));
    if (!ok) return;
    const QString executable = QCoreApplication::applicationFilePath();
    const QStringList arguments = webapp::launchArguments(QUrl(url.adjusted(QUrl::RemoveFragment)));
    bool created = false;
    QString where;
#ifdef Q_OS_WIN
    where = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    const QString link = QDir(where).filePath(name + QStringLiteral(".lnk"));
    const QString script = webapp::powershellShortcutScript(QDir::toNativeSeparators(link), QDir::toNativeSeparators(executable),
                                                            arguments, QDir::toNativeSeparators(executable), url.host());
    created = QProcess::execute(QStringLiteral("powershell"),
        {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-ExecutionPolicy"),
         QStringLiteral("Bypass"), QStringLiteral("-Command"), script}) == 0 && QFile::exists(link);
#else
    where = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    QDir().mkpath(where);
    QFile entry(QDir(where).filePath(name + QStringLiteral(".desktop")));
    created = entry.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && entry.write(webapp::desktopEntry(name, executable, arguments, {}).toUtf8()) >= 0;
#endif
    if (created) statusBar()->showMessage(QStringLiteral("Застосунок «%1» створено: %2").arg(name, QDir::toNativeSeparators(where)), StatusTimeoutMs);
    else QMessageBox::warning(this, QStringLiteral("DMU"), QStringLiteral("Не вдалося створити ярлик застосунку."));
}

void BrowserWindow::importMaliciousList()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Список шкідливих і фішингових сайтів"), {},
        QStringLiteral("Списки хостів (*.txt *.list);;Усі файли (*.*)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024 * 1024) {
        QMessageBox::warning(this, QStringLiteral("DMU Safety"), QStringLiteral("Файл не вдалося прочитати (до 64 МБ)."));
        return;
    }
    const int added = safety_.addHostList(QString::fromUtf8(file.readAll()));
    if (added == 0) {
        QMessageBox::warning(this, QStringLiteral("DMU Safety"), QStringLiteral("У файлі немає нових доменів."));
        return;
    }
    if (!options_.isEphemeral()) safety_.saveToFile(dataRoot_ + QStringLiteral("/filters/malicious.txt"));
    statusBar()->showMessage(QStringLiteral("Додано %1 шкідливих хостів (усього %2)").arg(added).arg(safety_.hostCount()),
                             StatusTimeoutMs);
}

void BrowserWindow::openSettings()
{
    SettingsDialog dialog(settings_, policy_, this);
    connect(&dialog, &SettingsDialog::clearBrowsingDataRequested, this,
            &BrowserWindow::clearBrowsingData);
    if (dialog.exec() != QDialog::Accepted) return;

    userSettings_ = withoutPolicyFields(dialog.result(), userSettings_, policy_);
    settings_ = applyPolicy(userSettings_, policy_);
    if (!saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_)) {
        QMessageBox::warning(this, QStringLiteral("DMU"), QStringLiteral("Не вдалося зберегти налаштування."));
    }
    applySettings();
    statusBar()->showMessage(
        QStringLiteral("Налаштування збережено. Зміна «очищення при виході» діє після перезапуску."),
        StatusTimeoutMs);
}

void BrowserWindow::showScreenshot(const QPixmap &image, const QString &note)
{
    if (image.isNull()) {
        statusBar()->showMessage(QStringLiteral("Не вдалося зробити знімок."), StatusTimeoutMs);
        return;
    }
    ScreenshotDialog dialog(image, note, this);
    dialog.exec();
}

void BrowserWindow::captureScreenshot()
{
    BrowserTab *tab = currentTab();
    if (!tab) return;

    QMenu menu(this);
    QAction *visible = menu.addAction(QStringLiteral("Видима область"));
    QAction *region = menu.addAction(QStringLiteral("Вибрана область"));
    QAction *full = menu.addAction(QStringLiteral("Вся сторінка"));
    QAction *chosen = menu.exec(QCursor::pos());
    if (!chosen) return;

    QWebEngineView *view = tab->view();
    if (chosen == visible) {
        showScreenshot(view->grab(), QString());
    } else if (chosen == region) {
        RegionSelector selector(view->grab(), this);
        selector.move(view->mapToGlobal(QPoint(0, 0)));
        if (selector.exec() == QDialog::Accepted) showScreenshot(selector.selection(), QString());
    } else if (chosen == full) {
        statusBar()->showMessage(QStringLiteral("Створення знімка всієї сторінки…"), 0);
        auto *capture = new FullPageCapture(view, this);
        connect(capture, &FullPageCapture::finished, this, [this, capture](const QPixmap &image, bool truncated) {
            capture->deleteLater();
            statusBar()->clearMessage();
            showScreenshot(image, truncated ? QStringLiteral("сторінку обрізано на 16 000 пікселів") : QString());
        });
        connect(capture, &FullPageCapture::failed, this, [this, capture](const QString &reason) {
            capture->deleteLater();
            statusBar()->showMessage(QStringLiteral("Знімок не створено: %1").arg(reason), StatusTimeoutMs);
        });
        capture->start();
    }
}

void BrowserWindow::setTabPinned(BrowserTab *tab, bool pinned)
{
    if (!tab || tab->isPinned() == pinned) return;
    tab->setPinned(pinned);
    // Pinned tabs form the leftmost group: the tab goes to the first slot after it.
    int others = 0;
    for (int i = 0; i < tabs_->count(); ++i) {
        const BrowserTab *other = tabAt(i);
        if (other && other != tab && other->isPinned()) ++others;
    }
    const int from = tabs_->indexOf(tab);
    if (from >= 0 && from != others) tabs_->tabBar()->moveTab(from, others);
    refreshTabLabel(tab);
    scheduleSessionSave();
}

void BrowserWindow::refreshTabLabel(BrowserTab *tab)
{
    const int index = tabs_->indexOf(tab);
    if (index < 0) return;
    const bool asleep = tab->sleepState() != BrowserTab::SleepState::Awake;
    const QString label = tab->isPinned() ? QStringLiteral("📌 ") + tabLabel(tab->title()).left(10)
                                          : tabLabel(tab->title());
    tabs_->setTabText(index, (asleep ? QStringLiteral("💤 ") : QString()) + label);
}

void BrowserWindow::activateCurrentTab()
{
    BrowserTab *tab = currentTab();
    if (!tab) return;
    tab->wake();
    tab->activateDeferred();
    tab->markActive();
    refreshTabLabel(tab);
}

void BrowserWindow::checkSleepingTabs()
{
    if (!settings_.sleepingTabs) return;
    const qint64 freezeAfter = static_cast<qint64>(settings_.sleepAfterMinutes) * 60 * 1000;
    const qint64 discardAfter = freezeAfter * 3;
    BrowserTab *current = currentTab();
    if (current) current->markActive();  // the visible tab never sleeps

    for (int i = 0; i < tabs_->count(); ++i) {
        BrowserTab *tab = tabAt(i);
        if (!tab || tab == current || !tab->canSleep()) continue;
        const qint64 idle = tab->idleMilliseconds();
        const auto state = tab->sleepState();
        if (idle >= discardAfter && state != BrowserTab::SleepState::Discarded) tab->sleep(true);
        else if (idle >= freezeAfter && state == BrowserTab::SleepState::Awake) tab->sleep(false);
        refreshTabLabel(tab);
    }
}

void BrowserWindow::toggleSplitScreen()
{
    BrowserTab *tab = currentTab();
    if (!tab) return;
    tab->toggleSplit();
    splitButton_->setChecked(tab->isSplit());
}

void BrowserWindow::refreshStartPages()
{
    for (int i = 0; i < tabs_->count(); ++i) {
        BrowserTab *tab = tabAt(i);
        if (tab && tab->isInternal()) showStartPage(tab);
    }
}

void BrowserWindow::previewAppearance(const Settings &appearance)
{
    settings_.themeMode = appearance.themeMode;
    settings_.accentColor = appearance.accentColor;
    settings_.backgroundImage = appearance.backgroundImage;
    settings_.accentFromImage = appearance.accentFromImage;
    settings_.startBackground = appearance.startBackground;
    settings_.backgroundDim = appearance.backgroundDim;
    settings_.backgroundFit = appearance.backgroundFit;
    settings_.backgroundZoom = appearance.backgroundZoom;
    settings_.backgroundPosX = appearance.backgroundPosX;
    settings_.backgroundPosY = appearance.backgroundPosY;
    settings_.backgroundBlur = appearance.backgroundBlur;
    theme::apply(settings_);
    refreshStartPages();
}

void BrowserWindow::updateReaderButton()
{
    if (readerButton_) readerButton_->setChecked(currentTab() && currentTab()->isReader());
    refreshReadingCenter();
}

void BrowserWindow::toggleReader()
{
    BrowserTab *tab = currentTab();
    if (!tab) return;
    if (tab->isReader()) {  // leave reader mode: back to the original page
        const QUrl origin = tab->readerOrigin();
        tab->setReaderOrigin({});
        tab->load(origin);
        updateReaderButton();
        return;
    }
    const QString scheme = tab->url().scheme().toLower();
    if (tab->isInternal() || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))) {
        statusBar()->showMessage(QStringLiteral("Режим читання доступний для веб-сторінок."), StatusTimeoutMs);
        updateReaderButton();
        return;
    }

    const QUrl url = tab->url();
    QPointer<BrowserTab> guard(tab);
    tab->page()->runJavaScript(reader::extractScript(), QWebEngineScript::ApplicationWorld,
        [this, guard, url](const QVariant &value) {
            if (!guard || guard->url() != url) return;
            QString error;
            const auto article = reader::parseArticle(value.toString(), &error);
            if (!article) {
                statusBar()->showMessage(error, StatusTimeoutMs);
                updateReaderButton();
                return;
            }
            guard->setReaderOrigin(url);
            guard->showInternalHtml(reader::renderHtml(*article, url, theme::effectiveDark(settings_.themeMode),
                                                       theme::effectiveAccent(settings_).name()));
            updateReaderButton();
        });
}

void BrowserWindow::searchTabs()
{
    QList<TabSearchDialog::Entry> entries;
    for (int i = 0; i < tabs_->count(); ++i) {
        const BrowserTab *tab = tabAt(i);
        if (!tab) continue;
        entries.append({i, tab->title(), tab->url(), tab->sleepState() != BrowserTab::SleepState::Awake});
    }
    TabSearchDialog dialog(entries, this);
    if (dialog.exec() == QDialog::Accepted && dialog.chosenIndex() >= 0) {
        tabs_->setCurrentIndex(dialog.chosenIndex());
    }
}

void BrowserWindow::showPrivacyDashboard()
{
    const BrowserTab *tab = currentTab();
    PrivacyDashboardDialog dialog(privacyStats_, permissions_, tab && !tab->isInternal() ? tab->url() : QUrl(), this);
    dialog.exec();
}

void BrowserWindow::showQrDialog()
{
    const BrowserTab *tab = currentTab();
    // Private / Tor / internal pages are never encoded: the code would leak the address.
    const bool encodable = tab && !options_.isEphemeral() && !tab->isInternal()
        && (tab->url().scheme() == QLatin1String("http") || tab->url().scheme() == QLatin1String("https"));
    QrDialog dialog(encodable ? tab->url() : QUrl(), this);
    connect(&dialog, &QrDialog::openRequested, this, [this](const QUrl &url) { openTab(url, false, false); });
    connect(&dialog, &QrDialog::searchRequested, this, [this](const QString &text) {
        openTab(url::fromUserInput(text, settings_.searchEngine), false, false);
    });
    dialog.exec();
}

void BrowserWindow::openPermissions()
{
    PermissionsDialog dialog(permissions_, this);
    dialog.exec();
}

void BrowserWindow::openCookies()
{
    CookiesDialog dialog(cookies_, this);
    dialog.exec();
}

void BrowserWindow::openAppearance()
{
    AppearanceDialog dialog(userSettings_, dataRoot_ + QStringLiteral("/theme/background.jpg"),
                            [this](const Settings &s) { previewAppearance(s); }, this);
    if (dialog.exec() != QDialog::Accepted) return;

    userSettings_.themeMode = dialog.result().themeMode;
    userSettings_.accentColor = dialog.result().accentColor;
    userSettings_.backgroundImage = dialog.result().backgroundImage;
    userSettings_.accentFromImage = dialog.result().accentFromImage;
    userSettings_.startBackground = dialog.result().startBackground;
    userSettings_.backgroundDim = dialog.result().backgroundDim;
    userSettings_.backgroundFit = dialog.result().backgroundFit;
    userSettings_.backgroundZoom = dialog.result().backgroundZoom;
    userSettings_.backgroundPosX = dialog.result().backgroundPosX;
    userSettings_.backgroundPosY = dialog.result().backgroundPosY;
    userSettings_.backgroundBlur = dialog.result().backgroundBlur;
    previewAppearance(userSettings_);
    if (!saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_)) {
        QMessageBox::warning(this, QStringLiteral("DMU"), QStringLiteral("Не вдалося зберегти оформлення."));
    }
}

void BrowserWindow::clearBrowsingData()
{
    profile_->clearHttpCache();
    profile_->cookieStore()->deleteAllCookies();
    history_->clear();
    if (syncService_) syncService_->markHistoryCleared(QDateTime::currentMSecsSinceEpoch());
    statusBar()->showMessage(QStringLiteral("Дані перегляду очищено."), StatusTimeoutMs);
}

void BrowserWindow::showPrivacyShield()
{
    const auto yesNo = [](bool value) { return value ? QStringLiteral("увімкнено") : QStringLiteral("вимкнено"); };
    const QString storage = options_.tor
        ? QStringLiteral("Tor: профіль off-the-record, cookies і кеш лише в пам'яті.")
        : options_.privateMode
            ? QStringLiteral("Приватний режим: нічого не зберігається на диск.")
            : QStringLiteral("Стандартний режим: cookies, кеш, історія та закладки у профілі «%1».")
                  .arg(options_.profile);

    const QString text = QStringLiteral(
        "%1\n\n"
        "Лише HTTPS: %2\n"
        "Global Privacy Control / DNT: %3\n"
        "Блокування трекерів: %4 (доменів: %5, заблоковано запитів: %6)\n"
        "Сторонні cookies: %7\n"
        "Плагіни: вимкнено. DNS prefetch: вимкнено. Hyperlink auditing: вимкнено.\n"
        "Сертифікати з помилками: завжди відхиляються.\n"
        "Дозволи сайтів: запит щоразу, за замовчуванням — заборона.\n"
        "Tor proxy: %8\n"
        "Політика організації: %9\n\n"
        "Це не заміна Tor Browser і не гарантує повну анонімність; "
        "не проходив незалежний аудит.")
        .arg(storage, yesNo(settings_.httpsOnly), yesNo(settings_.sendGpc),
             yesNo(settings_.blockTrackers))
        .arg(filter_->blockedHostCount())
        .arg(filter_->blockedRequestCount())
        .arg(yesNo(settings_.blockThirdPartyCookies),
             options_.tor ? options_.socksEndpoint : QStringLiteral("вимкнено"),
             (policy_.blockedDomains.isEmpty() && policy_.allowOnlyDomains.isEmpty())
                 ? QStringLiteral("немає / типова") : QStringLiteral("застосовується"));
    QMessageBox::information(this, QStringLiteral("DMU Privacy Shield"), text);
}

void BrowserWindow::showAbout()
{
    QMessageBox::about(this, QStringLiteral("Про DMU Browser"),
        QStringLiteral("<b>DMU Browser %1</b><br>Qt %2 · Chromium %3<br><br>"
                       "Браузер на Qt WebEngine для професійного використання.<br><br>"
                       "<b>Автор:</b> %4<br>%5<br>%6")
            .arg(appVersion(), QString::fromLatin1(qVersion()),
                 QString::fromLatin1(qWebEngineChromiumVersion()),
                 authorName().toHtmlEscaped(), authorLine().toHtmlEscaped(),
                 copyrightLine().toHtmlEscaped()));
}

void BrowserWindow::printCurrent()
{
    BrowserTab *tab = currentTab();
    if (!tab) return;
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Зберегти як PDF"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/page.pdf",
        QStringLiteral("PDF (*.pdf)"));
    if (!path.isEmpty()) tab->printToPdf(path);
}

void BrowserWindow::switchProfile()
{
    bool accepted = false;
    const QString name = QInputDialog::getText(
        this, QStringLiteral("Профілі DMU"),
        QStringLiteral("Назва профілю (латиниця, цифри, дефіс, _; до 32 символів):"),
        QLineEdit::Normal, options_.profile, &accepted).trimmed();
    if (!accepted || name.isEmpty() || name == options_.profile) return;
    if (!isValidProfileName(name)) {
        QMessageBox::warning(this, QStringLiteral("Профілі DMU"),
                             QStringLiteral("Некоректна назва профілю."));
        return;
    }
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(),
                                 {QStringLiteral("--profile=") + name})) {
        QMessageBox::critical(this, QStringLiteral("Профілі DMU"),
                              QStringLiteral("Не вдалося запустити DMU з новим профілем."));
    }
}

void BrowserWindow::launchSibling(const QStringList &arguments)
{
    QStringList args = arguments;
    if (!args.contains(QStringLiteral("--tor"))) args << "--profile=" + options_.profile;
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), args)) {
        QMessageBox::critical(this, QStringLiteral("DMU"), QStringLiteral("Не вдалося запустити нове вікно."));
    }
}

void BrowserWindow::checkTorProxy()
{
    QString host;
    quint16 port = 0;
    if (!splitSocksEndpoint(options_.socksEndpoint, &host, &port)) return;

    auto *socket = new QTcpSocket(this);
    connect(socket, &QTcpSocket::connected, socket, &QObject::deleteLater);
    connect(socket, &QAbstractSocket::errorOccurred, this, [this, socket] {
        socket->deleteLater();
        const QString executable = TorManager::defaultExecutable();
        if (TorManager::canAutostart(options_.socksEndpoint, executable)) {
            startBundledTor(executable);
            return;
        }
        auto *box = new QMessageBox(QMessageBox::Warning, QStringLiteral("DMU Tor"),
            QStringLiteral("Tor SOCKS-проксі %1 недоступний.\nСторінки не завантажуватимуться "
                           "(трафік не піде напряму). Запустіть Tor "
                           "(scripts/Start-DMU-Tor.ps1) і перезапустіть вікно.")
                .arg(options_.socksEndpoint), QMessageBox::Ok, this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    });
    socket->connectToHost(host, port);
}

void BrowserWindow::startBundledTor(const QString &executable)
{
    tor_ = new TorManager(this);
    torStatusLabel_ = new QLabel(QStringLiteral("Tor: запуск…"), this);
    statusBar()->addPermanentWidget(torStatusLabel_);

    connect(tor_, &TorManager::progress, this, [this](int percent) {
        torStatusLabel_->setText(QStringLiteral("Tor: підключення %1%").arg(percent));
    });
    connect(tor_, &TorManager::ready, this, [this] {
        torStatusLabel_->setText(QStringLiteral("Tor: підключено"));
        for (int i = 0; i < tabs_->count(); ++i) {
            BrowserTab *tab = tabAt(i);
            if (tab && !tab->isInternal()) tab->view()->reload();
        }
    });
    connect(tor_, &TorManager::failed, this, [this](const QString &reason) {
        torStatusLabel_->setText(QStringLiteral("Tor: помилка"));
        auto *box = new QMessageBox(QMessageBox::Warning, QStringLiteral("DMU Tor"),
            QStringLiteral("Вбудований Tor не запустився:\n%1").arg(reason),
            QMessageBox::Ok, this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    });

    const QString workDirectory = dataRoot_ + QStringLiteral("/tor");
    if (!tor_->start(executable, options_.socksEndpoint, workDirectory)) {
        torStatusLabel_->setText(QStringLiteral("Tor: помилка"));
    }
}

// ---------------------------------------------------------------- session

QString BrowserWindow::sessionPath() const { return profileRoot_ + QStringLiteral("/session.json"); }

void BrowserWindow::scheduleSessionSave()
{
    if (options_.isEphemeral() || closing_) return;
    sessionTimer_.start();
}

void BrowserWindow::saveSession()
{
    if (options_.isEphemeral() || !policy_.allowHistory) return;
    QJsonArray urls;
    QJsonArray pinned;
    for (int i = 0; i < tabs_->count(); ++i) {
        const BrowserTab *tab = tabAt(i);
        if (!tab) continue;
        // A reader view is stored as the page it was made from.
        const QUrl url = tab->isReader() ? tab->readerOrigin() : tab->url();
        if ((tab->isReader() || !tab->isInternal()) && url.isValid()) {
            urls.append(url.toString(QUrl::FullyEncoded));
            if (tab->isPinned()) pinned.append(url.toString(QUrl::FullyEncoded));
        }
    }
    writeJsonAtomic(sessionPath(), QJsonDocument(QJsonObject{
        {"tabs", urls}, {"pinned", pinned}, {"current", tabs_->currentIndex()}}));
    saveGroups();
}

QStringList BrowserWindow::loadSession(int *currentIndex, QStringList *pinned) const
{
    QStringList urls;
    const auto document = readJsonFile(sessionPath());
    if (!document || !document->isObject()) return urls;

    for (const QJsonValue &value : document->object().value("tabs").toArray()) {
        const QUrl url(value.toString(), QUrl::StrictMode);
        const QString scheme = url.scheme();
        if (url.isValid() && (scheme == QLatin1String("http") || scheme == QLatin1String("https"))
            && urls.size() < MaximumTabs) {
            urls.append(url.toString(QUrl::FullyEncoded));
        }
    }
    if (pinned) {
        for (const QJsonValue &value : document->object().value("pinned").toArray()) pinned->append(value.toString());
    }
    if (currentIndex) *currentIndex = document->object().value("current").toInt();
    return urls;
}

void BrowserWindow::closeEvent(QCloseEvent *event)
{
    if (!closing_) {
        saveSession();
        closing_ = true;
        sessionTimer_.stop();
        if (!options_.isEphemeral()) {  // sites marked as forgotten lose their cookies when the browser is closed
            for (const QString &site : forgetSites_.sites()) cookies_->removeSite(site);
        }
        if (settings_.clearDataOnExit && !options_.isEphemeral()) {
            profile_->clearHttpCache();
            profile_->cookieStore()->deleteAllCookies();
            history_->clear();
        }
        syncTimer_.stop();
        if (syncService_) {
            const sync::Config syncConfig = syncService_->config();
            // Не синхронізуємо при виході, якщо вмикнено очищення даних: історія з хмари повернулася б назад.
            if (!settings_.clearDataOnExit && syncConfig.enabled && syncConfig.autoSync && syncService_->hasPassphrase()) runSyncBlocking();
        }
        bookmarks_->flush();
        history_->flush();
    }
    if (!options_.isEphemeral()) {
        QSettings store(dataRoot_ + QStringLiteral("/window.ini"), QSettings::IniFormat);
        store.setValue(QStringLiteral("geometry"), saveGeometry());
    }
    QMainWindow::closeEvent(event);
}

} // namespace dmu
