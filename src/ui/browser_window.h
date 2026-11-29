#pragma once

#include "core/containers.h"
#include "core/video.h"
#include "core/video_library.h"
#include "privacy/cosmetic_filters.h"
#include "net/list_updater.h"
#include "tabs/tab_archive.h"
#include "privacy/forget_sites.h"
#include "privacy/list_subscriptions.h"
#include "privacy/safe_browsing.h"
#include "core/launch_options.h"
#include "core/policy.h"
#include "core/settings.h"
#include "tabs/offline_catalog.h"
#include "sync/sync_service.h"
#include "tabs/tab_groups.h"

#include <QHash>
#include <QList>
#include <QPixmap>
#include <QPointer>
#include <QMainWindow>
#include <QUrl>
#include <QStringList>
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>

class QAction;
class QCompleter;
class QLabel;
class QLineEdit;
class QMenu;
class QStringListModel;
class QToolBar;
class QToolButton;
class QWebEngineProfile;

class QFrame;
class QTimer;
class QNetworkAccessManager;
class QPushButton;

class QWebEngineDownloadRequest;

namespace dmu {

class BrowserTab;
class CloudSyncDialog;
class ReadingCenter;
class TabPreview;
class SpeechPanel;
class AssistantDialog;
class DownloadManager;
class DownloadsDialog;
class FilterInterceptor;
class PasswordVault;
class PermissionPrompter;
class TabWidget;
class TorManager;
class ExtensionStore;
class CookieList;
class PermissionStore;
namespace privacy { class PrivacyStatsStore; }
class UrlRecordStore;
class ZoomStore;

// Composition root: owns the profile and shared services, and wires tabs,
// toolbar, menus and dialogs together.
class BrowserWindow final : public QMainWindow
{
    Q_OBJECT

public:
    BrowserWindow(LaunchOptions options, Policy policy, QString dataRoot,
                  QWidget *parent = nullptr);
    ~BrowserWindow() override;

    // Opens URLs forwarded by another launch of DMU for the same profile.
    void openExternalUrls(const QList<QUrl> &urls);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    // construction
    void setupProfile();
    void setupToolbar();
    void setupActions();
    void setupStatusBar();
    void startInitialTabs();
    void checkTorProxy();
    void startBundledTor(const QString &executable);

    // tabs
    BrowserTab *openTab(const QUrl &url, bool background = false,
                        bool showStartPage = true, const QString &container = QString());
    void closeTab(int index);
    void reopenClosedTab();
    void showTabMenu(int index, const QPoint &globalPos);

    // tab groups, workspaces, offline copies (browser_window_workspaces.cpp)
    void loadTabOrganizer();
    void saveGroups();
    void restoreGroupAssignments();
    void applyGroupStyle(BrowserTab *tab);
    void addGroupMenu(QMenu *menu, BrowserTab *tab);
    void showWorkspacesMenu();
    void autoGroupTabs();
    void saveSessionToFile();
    void openSessionFromFile();

    // Smart Video Player (browser_window_video.cpp)
    void applyVideoScript();
    void pushVideoConfig();
    void setVideoRate(int percent);
    void toggleVideoPip();
    void buildVideoMenu(QMenu *parent);

    // cloud sync (browser_window_sync.cpp)
    void showSyncDialog();
    void showAssistant();  // browser_window_assistant.cpp
    void runSync(bool manual);
    void runSyncBlocking();
    void autoSyncIfDue();
    sync::Options allowedSyncOptions() const;
    sync::Local collectSyncLocal(const sync::Options &options) const;
    void finishSync(const sync::SyncService::Result &result, const sync::Options &options, qint64 startedMs, bool manual);
    tabs::Workspace snapshotWorkspace(const QString &id, const QString &name, int color) const;
    void saveWorkspace(const QString &name, int color);
    void switchWorkspace(const QString &id);
    void persistWorkspaces();
    bool interceptOfflineDownload(QWebEngineDownloadRequest *request);
    void saveOffline(BrowserTab *tab, bool automatic);
    void persistOffline();
    void showOfflineMenu();
    void openOfflineCopy(const tabs::OfflineEntry &entry, BrowserTab *into = nullptr);
    void onTabLoadFinished(BrowserTab *tab, bool ok);
    QString offlineDir() const;
    void setupTranslateBar(QWidget *parent);
    QNetworkAccessManager *translateNetwork();
    void translateTab(BrowserTab *tab, const QString &language);
    void showOriginal(BrowserTab *tab);
    void refreshTranslateBar();
    void offerTranslation(BrowserTab *tab);
    void offerHttpFallback(BrowserTab *tab, const QUrl &failed);
    void selectTabOffset(int offset);
    void runMouseGesture(BrowserTab *tab, const QString &path);
    void applyMouseGestures();
    BrowserTab *currentTab() const;
    BrowserTab *tabAt(int index) const;
    void wireTab(BrowserTab *tab);
    void goHome(BrowserTab *tab);
    void showStartPage(BrowserTab *tab);

    // ui state
    void navigateFromAddressBar();
    void updateAddress();
    void updateNavigationButtons();
    void updateBookmarkButton();
    void updateWindowTitle();
    void updateCompleter();
    void toggleFullScreen(bool on);

    // settings / services
    void applySettings();
    void openSettings();
    void openAppearance();
    void openCookies();
    void openPermissions();
    void searchTabs();
    void toggleReader();
    void updateReaderButton();
    void toggleSplitScreen();
    void checkSleepingTabs();
    void refreshTabLabel(BrowserTab *tab);
    void activateCurrentTab();
    void captureScreenshot();
    void showScreenshot(const QPixmap &image, const QString &note);
    void previewAppearance(const Settings &appearance);
    void refreshStartPages();
    void clearBrowsingData();
    void showPrivacyShield();
    void showPrivacyDashboard();
    void showQrDialog();
    void applyShield();
    void sweepPermissions();
    void showAbout();
    void showLibrary(int tabIndex);
    void showExtensions();
    void applyExtensions();
    void showDownloads();
    void showPasswordVault();
    void importFilterList();
    void importMaliciousList();
    void installAsApp();
    void toggleForgetCurrentSite();
    void toggleReadingCenter();
    void loadSubtitleFile();
    void sampleVideo();
    void resumeVideo(BrowserTab *tab);
    void saveVideoLibrary();
    void showSubscriptions();
    void updateSubscriptions(bool all);
    void applySubscription(const QString &id, bool ok, const QByteArray &body, const QString &message);
    void saveSubscriptions();
    void captureThumbnail(BrowserTab *tab);
    void showTabPreview();
    // containers: isolated cookie/storage spaces opened in the same window
    QWebEngineProfile *profileFor(const QString &containerId);
    QList<QWebEngineProfile *> allProfiles() const;
    void configureProfile(QWebEngineProfile *profile);
    void saveContainers();
    void buildContainersMenu(QMenu *menu);
    void createContainer();
    void deleteContainer(const QString &id);
    QString containerOf(const BrowserTab *tab) const;
    void archiveStaleTabs(bool manual);
    void saveTabArchive();
    void reopenClosedGroup(int index);
    void setArchiveDays(int days);
    video::SubtitleStyle subtitleStyle() const;
    void refreshReadingCenter();
    void forgetClosedSite(const QString &site, const QString &container);
    CookieList *cookieListFor(const QString &container) const;  // main profile (empty id) or a container
    void toggleBookmark();
    void printCurrent();
    void launchSibling(const QStringList &arguments);
    void switchProfile();

    // session
    QString sessionPath() const;
    void scheduleSessionSave();
    void saveSession();
    QStringList loadSession(int *currentIndex, QStringList *pinned = nullptr) const;
    void setTabPinned(BrowserTab *tab, bool pinned);

    QAction *createAction(const QString &text, const QKeySequence &shortcut,
                          std::function<void()> handler);

    LaunchOptions options_;
    Policy policy_;
    QString dataRoot_;
    QString profileRoot_;
    Settings userSettings_;
    Settings settings_;

    QWebEngineProfile *profile_{};
    FilterInterceptor *filter_{};
    privacy::ForgetSites forgetSites_;   // sites whose data is erased when their last tab is closed
    QAction *forgetAction_{};
    ReadingCenter *readingCenter_{};
    video::VideoLibrary videoLibrary_;  // history, favourites and resume positions of videos
    QTimer *videoTimer_{};
    privacy::SubscriptionStore subscriptions_;  // filter lists that update themselves
    ListUpdater *listUpdater_{};
    QTimer *subscriptionTimer_{};
    containers::ContainerStore containerStore_;
    QHash<QString, QWebEngineProfile *> containerProfiles_;
    QHash<QString, CookieList *> containerCookies_;  // cookies of each container (for the dialog and for downloads)
    tabs::TabArchive tabArchive_;         // tabs closed after a long time of inactivity
    tabs::ClosedGroups closedGroups_;     // recently closed groups, to bring them back whole
    QTimer *archiveTimer_{};
    TabPreview *tabPreview_{};  // card with a thumbnail of the tab under the mouse
    QTimer *previewTimer_{};
    QTimer *thumbnailTimer_{};
    int previewIndex_{-1};
    bool videoDirty_{false};
    QHash<QString, int> articleCharacters_;  // url -> characters of the article (-1: not an article)
    privacy::SafeBrowsing safety_;       // known malicious hosts + phishing heuristics
    privacy::CosmeticFilters cosmetic_;  // element-hiding rules imported with the filter lists
    DownloadManager *downloads_{};
    PermissionPrompter *prompter_{};
    UrlRecordStore *bookmarks_{};
    UrlRecordStore *history_{};
    std::shared_ptr<sync::SyncService> syncService_;   // null in private / Tor windows
    QPointer<CloudSyncDialog> syncDialog_;
    QPointer<AssistantDialog> assistantDialog_;
    QTimer syncTimer_;
    QList<QPair<QString, sync::Device>> syncDevices_;
    bool syncRunning_{false};
    ZoomStore *zoom_{};
    QStringList sessionHttpHosts_;   // HTTP allowed for this session only, never saved
    QStringList httpAskedHosts_;
    PasswordVault *vault_{};
    DownloadsDialog *downloadsDialog_{};
    std::shared_ptr<std::atomic<bool>> blockThirdPartyCookies_;

    TabWidget *tabs_{};
    QToolBar *toolbar_{};
    QLineEdit *address_{};
    QLabel *securityLabel_{};
    QLabel *blockedLabel_{};
    QLabel *torStatusLabel_{};
    QNetworkAccessManager *translateNetwork_{};
    QFrame *translateBar_{};
    SpeechPanel *speechPanel_{};
    QLabel *translateLabel_{};
    QPushButton *translateAction_{};
    QPushButton *translateNever_{};
    QToolButton *translateButton_{};
    QToolButton *splitButton_{};
    QToolButton *readerButton_{};
    QTimer *sleepTimer_{};
    QPointer<BrowserTab> offerTab_;
    QUrl offerPageUrl_;
    QString offerLanguage_;
    QStringList translateNeverHosts_;
    TorManager *tor_{};
    ExtensionStore *extensions_{};
    CookieList *cookies_{};
    PermissionStore *permissions_{};
    QToolButton *backButton_{};
    QToolButton *forwardButton_{};
    QToolButton *reloadButton_{};
    QToolButton *bookmarkButton_{};
    QMenu *mainMenu_{};
    QAction *vaultAction_{};
    QCompleter *completer_{};
    QStringListModel *completions_{};

    QStringList closedTabs_;
    tabs::TabGroups groups_;
    tabs::WorkspaceStore workspaces_;
    tabs::OfflineCatalog offline_;
    QHash<QString, tabs::OfflineEntry> offlineInFlight_;  // target path -> entry being written
    QTimer sessionTimer_;
    QTimer permissionSweepTimer_;
    privacy::PrivacyStatsStore *privacyStats_{};
    QTimer statsTimer_;
    bool recordHistory_{false};
    bool closing_{false};
};

} // namespace dmu
