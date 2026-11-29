// Tab groups, workspaces and offline copies: the Windows counterpart of the Android features.
#include "browser_window.h"

#include "browser_page.h"
#include "browser_tab.h"
#include "cookies_dialog.h"
#include "tab_widget.h"
#include "core/json_io.h"
#include "net/download_manager.h"
#include "privacy/site_utils.h"
#include "net/filter_interceptor.h"
#include "privacy/stats_store.h"
#include "tabs/auto_group.h"

#include <QActionGroup>
#include <QColor>
#include <QWebEngineScriptCollection>
#include <QWebEngineProfile>
#include <QWebEngineCookieStore>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QInputDialog>
#include <QLineEdit>
#include <QPalette>
#include <QPixmap>
#include <QFileDialog>
#include <QSaveFile>
#include <QMessageBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QMenu>
#include <QNetworkInformation>
#include <QStatusBar>
#include <QTabBar>
#include <QWebEngineDownloadRequest>
#include <QWebEnginePage>
#include <QWebEngineView>

namespace dmu {

namespace {

constexpr int StatusMs = 5000;
const char GroupProperty[] = "dmuGroup";

const QList<QColor> &groupPalette()
{
    static const QList<QColor> colors{QColor(0x1A73E8), QColor(0xD93025), QColor(0x188038), QColor(0xB06000),
                                      QColor(0x9334E6), QColor(0xE8710A), QColor(0x12B5CB), QColor(0x5F6368)};
    return colors;
}

const QStringList &colorNames()
{
    static const QStringList names{"Синій", "Червоний", "Зелений", "Жовтий", "Фіолетовий", "Помаранчевий", "Бірюзовий", "Сірий"};
    return names;
}

int askColor(QWidget *parent, const QString &title, bool *ok)
{
    const QString chosen = QInputDialog::getItem(parent, title, QStringLiteral("Колір"), colorNames(), 0, false, ok);
    return colorNames().indexOf(chosen);
}

int groupOf(const BrowserTab *tab) { return tab->property(GroupProperty).toInt(); }

} // namespace

QString BrowserWindow::offlineDir() const { return profileRoot_ + QStringLiteral("/offline"); }

void BrowserWindow::persistWorkspaces()
{
    if (!options_.isEphemeral()) writeJsonAtomic(profileRoot_ + QStringLiteral("/workspaces.json"), workspaces_.toJson());
}

void BrowserWindow::persistOffline()
{
    if (!options_.isEphemeral()) writeJsonAtomic(profileRoot_ + QStringLiteral("/offline.json"), offline_.toJson());
}

void BrowserWindow::loadTabOrganizer()
{
    if (options_.isEphemeral()) return;  // nothing is stored or opened from disk in private windows
    if (const auto doc = readJsonFile(profileRoot_ + QStringLiteral("/workspaces.json"))) workspaces_ = tabs::WorkspaceStore::fromJson(*doc);
    if (const auto doc = readJsonFile(profileRoot_ + QStringLiteral("/offline.json"))) offline_ = tabs::OfflineCatalog::fromJson(*doc);
    if (const auto doc = readJsonFile(profileRoot_ + QStringLiteral("/groups.json")))
        groups_ = tabs::TabGroups::fromJson(doc->object().value("groups").toArray());
    QDir().mkpath(offlineDir());
    BrowserPage::setOfflineDirectory(offlineDir());
    downloads_->setInterceptor([this](QWebEngineDownloadRequest *r) { return interceptOfflineDownload(r); });

    if (QNetworkInformation::loadDefaultBackend()) {
        if (auto *info = QNetworkInformation::instance()) {
            connect(info, &QNetworkInformation::reachabilityChanged, this, [this](QNetworkInformation::Reachability r) {
                if (r == QNetworkInformation::Reachability::Online && !offline_.pending().isEmpty()) {
                    statusBar()->showMessage(QStringLiteral("Мережа з'явилась: у черзі %1 сторінок (меню «Офлайн-сторінки»)")
                                                 .arg(offline_.pending().size()), StatusMs * 2);
                }
            });
        }
    }
}

// ---------------------------------------------------------------- groups

void BrowserWindow::saveGroups()
{
    if (options_.isEphemeral()) return;
    QJsonArray assign;
    for (int i = 0; i < tabs_->count(); ++i) {
        const BrowserTab *tab = tabAt(i);
        if (tab && !tab->isInternal() && groupOf(tab) != tabs::NoGroup)
            assign.append(QJsonObject{{"url", tab->url().toString(QUrl::FullyEncoded)}, {"group", groupOf(tab)}});
    }
    writeJsonAtomic(profileRoot_ + QStringLiteral("/groups.json"),
                    QJsonDocument(QJsonObject{{"groups", groups_.toJson()}, {"assign", assign}}));
}

void BrowserWindow::restoreGroupAssignments()
{
    const auto doc = readJsonFile(profileRoot_ + QStringLiteral("/groups.json"));
    if (!doc) return;
    QHash<QString, int> byUrl;
    for (const QJsonValue &v : doc->object().value("assign").toArray())
        byUrl.insert(v.toObject().value("url").toString(), v.toObject().value("group").toInt());
    for (int i = 0; i < tabs_->count(); ++i) {
        BrowserTab *tab = tabAt(i);
        const int id = tab ? byUrl.value(tab->url().toString(QUrl::FullyEncoded), tabs::NoGroup) : tabs::NoGroup;
        if (tab && groups_.get(id)) {
            tab->setProperty(GroupProperty, id);
            applyGroupStyle(tab);
        }
    }
}

void BrowserWindow::applyGroupStyle(BrowserTab *tab)
{
    const int index = tabs_->indexOf(tab);
    if (index < 0) return;
    const auto group = groups_.get(groupOf(tab));
    QTabBar *bar = tabs_->tabBar();
    // a group colours its tabs; a tab outside any group takes the colour of its container
    const containers::Container *container = containerStore_.find(containerOf(tab));
    bar->setTabTextColor(index, group ? groupPalette().at(group->color)
                                      : container ? groupPalette().at(container->color) : bar->palette().color(QPalette::WindowText));
    QString tip;
    if (group) tip = group->name + (group->category.isEmpty() ? QString() : QStringLiteral(" · ") + group->category);
    if (container) tip += (tip.isEmpty() ? QString() : QStringLiteral("\n")) + QStringLiteral("Контейнер: %1").arg(container->name);
    bar->setTabToolTip(index, tip);
}

void BrowserWindow::addGroupMenu(QMenu *menu, BrowserTab *tab)
{
    QMenu *sub = menu->addMenu(QStringLiteral("Група вкладок"));
    for (const tabs::TabGroup &g : groups_.groups()) {
        QAction *action = sub->addAction(g.name + (g.category.isEmpty() ? QString() : QStringLiteral(" · ") + g.category));
        action->setCheckable(true);
        action->setChecked(groupOf(tab) == g.id);
        QPixmap dot(12, 12);
        dot.fill(groupPalette().at(g.color));
        action->setIcon(QIcon(dot));
        connect(action, &QAction::triggered, this, [this, tab, id = g.id] {
            tab->setProperty(GroupProperty, id);
            applyGroupStyle(tab);
            scheduleSessionSave();
        });
    }
    sub->addAction(QStringLiteral("Нова група…"), this, [this, tab] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("Нова група"), QStringLiteral("Назва"), QLineEdit::Normal, {}, &ok);
        if (!ok) return;
        const QString category = QInputDialog::getText(this, QStringLiteral("Нова група"),
                                                       QStringLiteral("Категорія (необов'язково)"), QLineEdit::Normal, {}, &ok);
        if (!ok) return;
        const int color = askColor(this, QStringLiteral("Нова група"), &ok);
        if (!ok) return;
        const auto group = groups_.create(name, color, category);
        if (!group) {
            statusBar()->showMessage(QStringLiteral("Не вдалося створити групу (порожня назва або ліміт)"), StatusMs);
            return;
        }
        tab->setProperty(GroupProperty, group->id);
        applyGroupStyle(tab);
        scheduleSessionSave();
    });
    const auto current = groups_.get(groupOf(tab));
    if (current) {
        sub->addSeparator();
        sub->addAction(QStringLiteral("Змінити «%1»…").arg(current->name), this, [this, id = current->id, old = current->name] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, QStringLiteral("Група"), QStringLiteral("Назва"), QLineEdit::Normal, old, &ok);
            if (!ok || !groups_.update(id, name, std::nullopt, std::nullopt)) return;
            const int color = askColor(this, QStringLiteral("Група"), &ok);
            if (ok) groups_.update(id, std::nullopt, color, std::nullopt);
            for (int i = 0; i < tabs_->count(); ++i)
                if (BrowserTab *t = tabAt(i); t && groupOf(t) == id) applyGroupStyle(t);
            scheduleSessionSave();
        });
        sub->addAction(QStringLiteral("Прибрати з групи"), this, [this, tab] {
            tab->setProperty(GroupProperty, tabs::NoGroup);
            applyGroupStyle(tab);
            scheduleSessionSave();
        });
        sub->addAction(QStringLiteral("Розгрупувати всі вкладки групи"), this, [this, id = current->id] {
            groups_.remove(id);
            for (int i = 0; i < tabs_->count(); ++i)
                if (BrowserTab *t = tabAt(i); t && groupOf(t) == id) { t->setProperty(GroupProperty, tabs::NoGroup); applyGroupStyle(t); }
            scheduleSessionSave();
        });
        sub->addAction(QStringLiteral("Закрити групу"), this, [this, id = current->id] {
            // remembered first, so that the whole group can be brought back from "Нещодавно закриті групи"
            if (const auto info = groups_.get(id)) {
                tabs::ClosedGroup closed{info->name, info->color, info->category, {}, QDateTime::currentMSecsSinceEpoch()};
                for (int i = 0; i < tabs_->count(); ++i)
                    if (BrowserTab *t = tabAt(i); t && groupOf(t) == id && !t->isInternal())
                        closed.tabs.append({t->url().toString(QUrl::FullyEncoded), t->title()});
                if (closedGroups_.add(closed) && !options_.isEphemeral()) {
                    QSaveFile file(dataRoot_ + QStringLiteral("/closed_groups.json"));
                    if (file.open(QIODevice::WriteOnly) && file.write(closedGroups_.toJson()) >= 0) file.commit();
                }
            }
            groups_.remove(id);
            for (int i = tabs_->count() - 1; i >= 0; --i)
                if (BrowserTab *t = tabAt(i); t && groupOf(t) == id) closeTab(i);
            scheduleSessionSave();
        });
    }
}

// ---------------------------------------------------------------- workspaces

tabs::Workspace BrowserWindow::snapshotWorkspace(const QString &id, const QString &name, int color) const
{
    tabs::Workspace ws;
    ws.id = id;
    ws.name = name;
    ws.color = color;
    ws.updatedAt = QDateTime::currentMSecsSinceEpoch();
    QList<int> usedIds;
    for (int i = 0; i < tabs_->count(); ++i) {
        const BrowserTab *tab = tabAt(i);
        const QString url = tab ? tab->url().toString(QUrl::FullyEncoded) : QString();
        if (!tab || tab->isInternal() || !tabs::WorkspaceStore::isSavable(url)) continue;
        const int gid = groups_.get(groupOf(tab)) ? groupOf(tab) : tabs::NoGroup;
        if (gid != tabs::NoGroup && !usedIds.contains(gid)) {
            usedIds.append(gid);
            const auto g = *groups_.get(gid);
            ws.groups.append({g.name, g.color, g.category});
        }
        if (i == tabs_->currentIndex()) ws.selected = int(ws.tabs.size());
        ws.tabs.append({url, tab->title(), gid == tabs::NoGroup ? -1 : int(usedIds.indexOf(gid)), tab->isPinned()});
    }
    return ws;
}

void BrowserWindow::saveWorkspace(const QString &name, int color)
{
    const auto saved = workspaces_.save(snapshotWorkspace(workspaces_.newId(), name, color));
    if (!saved) {
        statusBar()->showMessage(QStringLiteral("Досягнуто ліміт робочих просторів"), StatusMs);
        return;
    }
    workspaces_.setActive(saved->id);
    persistWorkspaces();
    statusBar()->showMessage(QStringLiteral("Простір «%1» збережено (%2 вкладок)").arg(saved->name).arg(saved->tabs.size()), StatusMs);
}

void BrowserWindow::switchWorkspace(const QString &id)
{
    const auto target = workspaces_.get(id);
    if (!target) return;
    // The workspace being left keeps the current state of its tabs.
    if (const auto active = workspaces_.get(workspaces_.activeId()); active && active->id != id)
        workspaces_.save(snapshotWorkspace(active->id, active->name, active->color));
    QList<BrowserTab *> old;
    for (int i = 0; i < tabs_->count(); ++i)
        if (BrowserTab *t = tabAt(i); t && !t->isInternal()) old.append(t);

    groups_ = tabs::TabGroups();
    QList<int> ids;
    for (const tabs::SavedGroup &g : target->groups) {
        const auto created = groups_.create(g.name, g.color, g.category);
        ids.append(created ? created->id : tabs::NoGroup);
    }
    QList<BrowserTab *> created;
    for (const tabs::SavedTab &t : target->tabs) {
        BrowserTab *tab = openTab(QUrl(), true, false);
        if (!tab) continue;
        tab->setDeferredUrl(QUrl(t.url));
        if (t.pinned) tab->setPinned(true);
        tab->setProperty(GroupProperty, t.group >= 0 && t.group < ids.size() ? ids.at(t.group) : tabs::NoGroup);
        refreshTabLabel(tab);
        applyGroupStyle(tab);
        created.append(tab);
    }
    // The new tabs exist first, so closing the old ones never closes the window.
    for (BrowserTab *tab : std::as_const(old)) {
        if (!created.isEmpty()) closeTab(tabs_->indexOf(tab));
    }
    if (created.isEmpty()) openTab(QUrl());
    else {
        tabs_->setCurrentIndex(tabs_->indexOf(created.at(qBound(0, target->selected, int(created.size()) - 1))));
        activateCurrentTab();
    }
    workspaces_.setActive(id);
    persistWorkspaces();
    scheduleSessionSave();
}

// ---------------------------------------------------------------- containers

QList<QWebEngineProfile *> BrowserWindow::allProfiles() const
{
    QList<QWebEngineProfile *> list{profile_};
    for (QWebEngineProfile *p : containerProfiles_) list.append(p);
    return list;
}

QString BrowserWindow::containerOf(const BrowserTab *tab) const
{
    return tab ? tab->property("container").toString() : QString();
}

void BrowserWindow::saveContainers()
{
    if (options_.isEphemeral()) return;
    QSaveFile file(dataRoot_ + QStringLiteral("/containers.json"));
    if (file.open(QIODevice::WriteOnly) && file.write(containerStore_.toJson()) >= 0) file.commit();
}

// The profile of a container (created on first use) or the main profile. Containers have their own folder with
// cookies, storage and cache; with "clear data on exit" they live in memory like the main profile.
QWebEngineProfile *BrowserWindow::profileFor(const QString &containerId)
{
    if (containerId.isEmpty() || options_.isEphemeral() || options_.tor || !containerStore_.find(containerId)) return profile_;
    if (QWebEngineProfile *existing = containerProfiles_.value(containerId)) return existing;
    const bool memoryOnly = settings_.clearDataOnExit;
    auto *profile = memoryOnly ? new QWebEngineProfile(this) : new QWebEngineProfile(QStringLiteral("dmu-") + containerId, this);
    const QString root = profileRoot_ + QStringLiteral("/containers/") + containerId;
    if (memoryOnly) {
        profile->setHttpCacheType(QWebEngineProfile::MemoryHttpCache);
        profile->setPersistentCookiesPolicy(QWebEngineProfile::NoPersistentCookies);
    } else {
        QDir().mkpath(root + QStringLiteral("/cache"));
        QDir().mkpath(root + QStringLiteral("/storage"));
        profile->setPersistentStoragePath(root + QStringLiteral("/storage"));
        profile->setCachePath(root + QStringLiteral("/cache"));
        profile->setHttpCacheType(QWebEngineProfile::DiskHttpCache);
        profile->setPersistentCookiesPolicy(QWebEngineProfile::AllowPersistentCookies);
    }
    containerProfiles_.insert(containerId, profile);
    containerCookies_.insert(containerId, new CookieList(profile->cookieStore(), this));  // watches the container's cookies
    configureProfile(profile);
    return profile;
}

// The same protections as the main profile: request filter, third-party cookie policy, downloads, scripts, settings.
void BrowserWindow::configureProfile(QWebEngineProfile *profile)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    profile->setPersistentPermissionsPolicy(QWebEngineProfile::PersistentPermissionsPolicy::AskEveryTime);
#endif
    profile->setUrlRequestInterceptor(filter_);
    auto flag = blockThirdPartyCookies_;
    privacy::PrivacyStatsStore *stats = privacyStats_;
    profile->cookieStore()->setCookieFilter([flag, stats](const QWebEngineCookieStore::FilterRequest &request) {
        if (stats && request.thirdParty) {
            const QString page = privacy::siteOf(request.firstPartyUrl.host(QUrl::EncodeUnicode));
            if (!page.isEmpty()) stats->noteCookie(page, request.origin.host(QUrl::EncodeUnicode));
        }
        return !(flag->load() && request.thirdParty);
    });
    connect(profile, &QWebEngineProfile::downloadRequested, downloads_, &DownloadManager::handleDownload);
    applySettings();  // profile settings and the scripts (shield, extensions, video) for every profile, the new one included
}

void BrowserWindow::createContainer()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Новий контейнер"),
        QStringLiteral("Назва (наприклад, Робота, Покупки, Банк):"), QLineEdit::Normal, {}, &ok);
    if (!ok) return;
    const QString id = containerStore_.add(name, containerStore_.count());
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("DMU"), QStringLiteral("Контейнер не створено: порожня або повторювана назва, або вже %1 контейнерів.")
                                 .arg(containers::ContainerStore::MaxContainers));
        return;
    }
    saveContainers();
    openTab(QUrl(), false, true, id);
}

void BrowserWindow::deleteContainer(const QString &id)
{
    const containers::Container *container = containerStore_.find(id);
    if (!container) return;
    int open = 0;
    for (int i = 0; i < tabs_->count(); ++i) open += containerOf(tabAt(i)) == id ? 1 : 0;
    if (QMessageBox::question(this, QStringLiteral("DMU"),
            QStringLiteral("Видалити контейнер «%1» разом з його cookie та даними сайтів?%2").arg(container->name,
                open ? QStringLiteral("\nЙого відкриті вкладки (%1) буде закрито.").arg(open) : QString()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    for (int i = tabs_->count() - 1; i >= 0; --i) {
        if (containerOf(tabAt(i)) == id) closeTab(i);
    }
    if (tabs_->count() == 0) openTab(QUrl());
    if (QWebEngineProfile *profile = containerProfiles_.value(id)) {
        profile->cookieStore()->deleteAllCookies();
        profile->clearHttpCache();
    }
    containerStore_.remove(id);  // the folder is deleted at the next start: it is locked while the profile lives
    saveContainers();
    statusBar()->showMessage(QStringLiteral("Контейнер видалено"), StatusMs);
}

void BrowserWindow::buildContainersMenu(QMenu *menu)
{
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        const bool usable = !options_.isEphemeral() && !options_.tor && !options_.isApp();
        if (!usable) {
            menu->addAction(QStringLiteral("Недоступно в приватному, Tor-вікні й застосунку"))->setEnabled(false);
            return;
        }
        for (const containers::Container &c : containerStore_.items()) {
            QMenu *sub = menu->addMenu(QStringLiteral("● ") + c.name);
            sub->addAction(QStringLiteral("Нова вкладка"), this, [this, id = c.id] { openTab(QUrl(), false, true, id); });
            sub->addAction(QStringLiteral("Відкрити цю сторінку тут"), this, [this, id = c.id] {
                BrowserTab *tab = currentTab();
                if (!tab || tab->isInternal()) return;
                const QUrl url = tab->isReader() ? tab->readerOrigin() : tab->url();
                if (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")) openTab(url, false, false, id);
            });
            if (const BrowserTab *tab = currentTab(); tab && !containers::ContainerStore::siteForHost(tab->url().host()).isEmpty()) {
                const QString site = containers::ContainerStore::siteForHost(tab->url().host());
                QAction *rule = sub->addAction(QStringLiteral("Завжди відкривати %1 тут").arg(site));
                rule->setCheckable(true);
                rule->setChecked(containerStore_.ruleFor(site) == c.id);
                connect(rule, &QAction::triggered, this, [this, site, id = c.id](bool on) {
                    if (on) containerStore_.setRule(site, id); else containerStore_.removeRule(site);
                    saveContainers();
                    statusBar()->showMessage(on ? QStringLiteral("%1 відкриватиметься в цьому контейнері").arg(site)
                                                : QStringLiteral("Правило для %1 прибрано").arg(site), StatusMs);
                });
            }
            sub->addSeparator();
            sub->addAction(QStringLiteral("Видалити контейнер…"), this, [this, id = c.id] { deleteContainer(id); });
        }
        if (containerStore_.count() == 0) menu->addAction(QStringLiteral("Контейнерів ще немає"))->setEnabled(false);
        menu->addSeparator();
        if (const BrowserTab *tab = currentTab(); tab && !containerStore_.ruleFor(tab->url().host()).isEmpty()) {
            const QString site = containers::ContainerStore::siteForHost(tab->url().host());
            menu->addAction(QStringLiteral("Не прив’язувати %1 до контейнера").arg(site), this, [this, site] {
                containerStore_.removeRule(site);
                saveContainers();
            });
        }
        menu->addAction(QStringLiteral("Новий контейнер…"), this, [this] { createContainer(); });
    });
}

// ---------------------------------------------------------------- archive of old tabs

void BrowserWindow::saveTabArchive()
{
    if (options_.isEphemeral()) return;
    QSaveFile file(dataRoot_ + QStringLiteral("/tab_archive.json"));
    if (file.open(QIODevice::WriteOnly) && file.write(tabArchive_.toJson()) >= 0) file.commit();
}

void BrowserWindow::setArchiveDays(int days)
{
    userSettings_.tabArchiveDays = days;
    settings_ = applyPolicy(userSettings_, policy_);
    saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_);
    statusBar()->showMessage(days > 0 ? QStringLiteral("Вкладки без використання понад %1 дн. архівуватимуться").arg(days)
                                      : QStringLiteral("Автоархівацію вимкнено"), StatusMs);
    if (days > 0) archiveStaleTabs(false);
}

// Closes the tabs that have not been used for a long time and keeps them in the archive (search / reopen).
void BrowserWindow::archiveStaleTabs(bool manual)
{
    if (options_.isEphemeral()) return;
    const int days = settings_.tabArchiveDays > 0 ? settings_.tabArchiveDays : (manual ? 7 : 0);
    if (days <= 0) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QList<tabs::StaleCandidate> candidates;
    for (int i = 0; i < tabs_->count(); ++i) {
        const BrowserTab *tab = tabAt(i);
        candidates.append(tab ? tabs::StaleCandidate{tab->url().toString(QUrl::FullyEncoded), tab->isPinned(), tab == currentTab(),
                                                     tab->isInternal(), tab->lastActiveMs()}
                              : tabs::StaleCandidate{{}, false, true, true, 0});
    }
    QList<int> stale = tabs::selectStaleTabs(candidates, now, days);
    if (stale.isEmpty()) {
        if (manual) statusBar()->showMessage(QStringLiteral("Немає вкладок, не використаних понад %1 дн.").arg(days), StatusMs);
        return;
    }
    if (tabs_->count() - stale.size() < 1) stale.removeLast();  // the window always keeps a tab
    int archived = 0;
    for (int k = stale.size() - 1; k >= 0; --k) {  // from the end: indexes stay valid while tabs close
        BrowserTab *tab = tabAt(stale.at(k));
        if (!tab) continue;
        QString groupName;
        if (const auto info = groups_.get(groupOf(tab))) groupName = info->name;
        if (tabArchive_.add({tab->url().toString(QUrl::FullyEncoded), tab->title(), groupName, now, tab->lastActiveMs()})) {
            closeTab(stale.at(k));
            ++archived;
        }
    }
    if (archived > 0) {
        saveTabArchive();
        statusBar()->showMessage(QStringLiteral("Заархівовано вкладок: %1 (Дані та синхронізація → Архів вкладок)").arg(archived), StatusMs);
    }
}

void BrowserWindow::reopenClosedGroup(int index)
{
    const auto closed = closedGroups_.take(index);
    if (!closed) return;
    if (!options_.isEphemeral()) {
        QSaveFile file(dataRoot_ + QStringLiteral("/closed_groups.json"));
        if (file.open(QIODevice::WriteOnly) && file.write(closedGroups_.toJson()) >= 0) file.commit();
    }
    const auto created = groups_.create(closed->name, closed->color, closed->category);
    const int groupId = created ? created->id : tabs::NoGroup;
    BrowserTab *first = nullptr;
    for (const auto &t : closed->tabs) {
        BrowserTab *tab = openTab(QUrl(), true, false);
        if (!tab) break;
        tab->setDeferredUrl(QUrl(t.first));
        tab->setProperty(GroupProperty, groupId);
        refreshTabLabel(tab);
        applyGroupStyle(tab);
        if (!first) first = tab;
    }
    if (first) {
        tabs_->setCurrentIndex(tabs_->indexOf(first));
        activateCurrentTab();
    }
    scheduleSessionSave();
    statusBar()->showMessage(QStringLiteral("Групу «%1» відновлено: %2 вкладок").arg(closed->name).arg(closed->tabs.size()), StatusMs);
}

// ---------------------------------------------------------------- automatic grouping

// Groups the tabs that have no group yet by topic (video, social networks, development …) or by site.
void BrowserWindow::autoGroupTabs()
{
    QList<tabs::AutoGroupTab> candidates;
    QList<BrowserTab *> owners;
    for (int i = 0; i < tabs_->count(); ++i) {
        BrowserTab *tab = tabAt(i);
        if (!tab || tab->isInternal() || groups_.get(groupOf(tab))) continue;
        candidates.append({tab->url(), tab->title()});
        owners.append(tab);
    }
    const QList<tabs::AutoGroupSuggestion> suggestions = tabs::suggestGroups(candidates);
    int grouped = 0;
    for (const tabs::AutoGroupSuggestion &suggestion : suggestions) {
        // a group of the same name is reused instead of creating a duplicate
        int groupId = tabs::NoGroup;
        for (const tabs::TabGroup &existing : groups_.groups()) {
            if (existing.name == suggestion.name) groupId = existing.id;
        }
        if (groupId == tabs::NoGroup) {
            const auto created = groups_.create(suggestion.name, suggestion.color, suggestion.category);
            if (!created) continue;  // group limit
            groupId = created->id;
        }
        for (const int index : suggestion.tabs) {
            BrowserTab *tab = owners.at(index);
            tab->setProperty(GroupProperty, groupId);
            applyGroupStyle(tab);
            ++grouped;
        }
    }
    scheduleSessionSave();
    statusBar()->showMessage(grouped > 0
        ? QStringLiteral("Згруповано вкладок: %1 (груп: %2)").arg(grouped).arg(suggestions.size())
        : QStringLiteral("Немає вкладок, які можна згрупувати за темою"), StatusMs);
}

// ---------------------------------------------------------------- whole session in one file

void BrowserWindow::saveSessionToFile()
{
    tabs::Workspace session = snapshotWorkspace(QString(), QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")), 0);
    if (session.tabs.isEmpty()) {
        statusBar()->showMessage(QStringLiteral("Немає вебсторінок для збереження"), StatusMs);
        return;
    }
    const QString suggested = QStringLiteral("dmu-session-%1.dmusession")
                                  .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmm")));
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Зберегти сесію"), suggested,
                                                      QStringLiteral("Сесія DMU (*.dmusession);;Усі файли (*.*)"));
    if (path.isEmpty()) return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(tabs::sessionFileToJson(session)) < 0 || !file.commit()) {
        QMessageBox::warning(this, QStringLiteral("DMU"), QStringLiteral("Не вдалося записати файл сесії."));
        return;
    }
    statusBar()->showMessage(QStringLiteral("Сесію збережено: %1 вкладок, %2 груп").arg(session.tabs.size()).arg(session.groups.size()),
                             StatusMs);
}

// Opens the tabs of a session file next to the current ones (nothing is closed); pages load when first shown.
void BrowserWindow::openSessionFromFile()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Відкрити сесію"), {},
                                                      QStringLiteral("Сесія DMU (*.dmusession);;Усі файли (*.*)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) {
        QMessageBox::warning(this, QStringLiteral("DMU"), QStringLiteral("Файл сесії не вдалося прочитати."));
        return;
    }
    const auto session = tabs::sessionFileFromJson(file.readAll());
    if (!session) {
        QMessageBox::warning(this, QStringLiteral("DMU"), QStringLiteral("Це не файл сесії DMU або він пошкоджений."));
        return;
    }
    constexpr int MaximumTabs = 60;  // same limit as when opening tabs in browser_window.cpp
    const int room = qMax(0, MaximumTabs - static_cast<int>(tabs_->count()));
    const int toOpen = qMin(static_cast<int>(session->tabs.size()), room);
    if (toOpen == 0) {
        QMessageBox::information(this, QStringLiteral("DMU"), QStringLiteral("Досягнуто ліміт відкритих вкладок."));
        return;
    }
    if (toOpen > 20 && QMessageBox::question(this, QStringLiteral("DMU"),
            QStringLiteral("Відкрити %1 вкладок із файлу?").arg(toOpen)) != QMessageBox::Yes) {
        return;
    }
    QList<int> ids;
    for (const tabs::SavedGroup &g : session->groups) {
        const auto created = groups_.create(g.name, g.color, g.category);
        ids.append(created ? created->id : tabs::NoGroup);
    }
    BrowserTab *selected = nullptr;
    for (int i = 0; i < toOpen; ++i) {
        const tabs::SavedTab &t = session->tabs.at(i);
        BrowserTab *tab = openTab(QUrl(), true, false);
        if (!tab) break;
        tab->setDeferredUrl(QUrl(t.url));
        if (t.pinned) tab->setPinned(true);
        tab->setProperty(GroupProperty, t.group >= 0 && t.group < ids.size() ? ids.at(t.group) : tabs::NoGroup);
        refreshTabLabel(tab);
        applyGroupStyle(tab);
        if (i == session->selected) selected = tab;
    }
    if (selected) {
        tabs_->setCurrentIndex(tabs_->indexOf(selected));
        activateCurrentTab();
    }
    scheduleSessionSave();
    statusBar()->showMessage(toOpen < session->tabs.size()
        ? QStringLiteral("Відкрито %1 з %2 вкладок (ліміт вкладок)").arg(toOpen).arg(session->tabs.size())
        : QStringLiteral("Відкрито вкладок: %1").arg(toOpen), StatusMs);
}

void BrowserWindow::showWorkspacesMenu()
{
    QMenu menu(this);
    menu.addAction(QStringLiteral("Зберегти поточні вкладки як простір…"), this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("Новий простір"), QStringLiteral("Назва"), QLineEdit::Normal, {}, &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        const int color = askColor(this, QStringLiteral("Новий простір"), &ok);
        if (ok) saveWorkspace(name, color);
    })->setEnabled(!options_.isEphemeral());
    menu.addSeparator();
    const auto all = workspaces_.all();
    if (all.isEmpty()) menu.addAction(QStringLiteral("Збережених просторів немає"))->setEnabled(false);
    for (const tabs::Workspace &ws : all) {
        QMenu *sub = menu.addMenu((ws.id == workspaces_.activeId() ? QStringLiteral("● ") : QString()) + ws.name
                                  + QStringLiteral(" (%1)").arg(ws.tabs.size()));
        sub->addAction(QStringLiteral("Відкрити"), this, [this, id = ws.id] { switchWorkspace(id); });
        sub->addAction(QStringLiteral("Перейменувати…"), this, [this, id = ws.id, old = ws.name] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, QStringLiteral("Перейменувати"), QStringLiteral("Назва"), QLineEdit::Normal, old, &ok);
            if (ok && workspaces_.rename(id, name)) persistWorkspaces();
        });
        sub->addAction(QStringLiteral("Видалити"), this, [this, id = ws.id] {
            workspaces_.remove(id);
            persistWorkspaces();
        });
    }
    menu.exec(QCursor::pos());
}

// ---------------------------------------------------------------- offline

void BrowserWindow::saveOffline(BrowserTab *tab, bool automatic)
{
    if (!tab || options_.isEphemeral() || tab->isInternal()) {
        if (!automatic) statusBar()->showMessage(QStringLiteral("Офлайн-збереження недоступне для цієї вкладки"), StatusMs);
        return;
    }
    const QString url = tab->url().toString(QUrl::FullyEncoded);
    if (!tabs::OfflineCatalog::isSavable(url) || !policy_.allowDownloads) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString id = offline_.newId(now);
    const QString path = QDir::cleanPath(offlineDir() + QLatin1Char('/') + id + QStringLiteral(".mhtml"));
    QDir().mkpath(offlineDir());
    offlineInFlight_.insert(path, {id, url, tab->title().left(200), id + QStringLiteral(".mhtml"), now, 0, automatic});
    tab->page()->save(path, QWebEngineDownloadRequest::MimeHtmlSaveFormat);
}

bool BrowserWindow::interceptOfflineDownload(QWebEngineDownloadRequest *request)
{
    if (!request->isSavePageDownload()) return false;
    const QString path = QDir::cleanPath(request->downloadDirectory() + QLatin1Char('/') + request->downloadFileName());
    const auto it = offlineInFlight_.find(path);
    if (it == offlineInFlight_.end()) return false;
    const tabs::OfflineEntry entry = it.value();
    offlineInFlight_.erase(it);
    request->setSavePageFormat(QWebEngineDownloadRequest::MimeHtmlSaveFormat);
    request->accept();
    connect(request, &QWebEngineDownloadRequest::isFinishedChanged, this, [this, request, entry, path] {
        if (!request->isFinished()) return;
        if (request->state() != QWebEngineDownloadRequest::DownloadCompleted) {
            QFile::remove(path);
            return;
        }
        tabs::OfflineEntry done = entry;
        done.bytes = QFileInfo(path).size();
        for (const tabs::OfflineEntry &gone : offline_.add(done)) QFile::remove(offlineDir() + QLatin1Char('/') + gone.file);
        persistOffline();
        if (!done.automatic) statusBar()->showMessage(QStringLiteral("Збережено для офлайн-читання"), StatusMs);
    });
    return true;
}

void BrowserWindow::openOfflineCopy(const tabs::OfflineEntry &entry, BrowserTab *into)
{
    const QString path = offlineDir() + QLatin1Char('/') + entry.file;
    if (!QFileInfo::exists(path)) {
        statusBar()->showMessage(QStringLiteral("Файл копії не знайдено"), StatusMs);
        return;
    }
    BrowserTab *tab = into ? into : currentTab();
    if (!tab || (!into && !tab->isInternal())) tab = openTab(QUrl(), false, false);
    if (tab) tab->view()->load(QUrl::fromLocalFile(path));
    statusBar()->showMessage(QStringLiteral("Збережена копія %1 від %2").arg(entry.url,
        QDateTime::fromMSecsSinceEpoch(entry.savedAt).toString(QStringLiteral("dd.MM.yyyy HH:mm"))), StatusMs * 2);
}

void BrowserWindow::onTabLoadFinished(BrowserTab *tab, bool ok)
{
    if (options_.isEphemeral() || tab->isInternal()) return;
    const QUrl current = tab->url();
    if (BrowserPage::isOfflineCopy(current)) return;
    const QString url = current.toString(QUrl::FullyEncoded);
    if (ok) {
        if (offline_.shouldAutoSave(url, QDateTime::currentMSecsSinceEpoch())) saveOffline(tab, true);
        return;
    }
    // A failed load only counts as "no network" when the system says so (a cancelled load is not a failure).
    const auto *info = QNetworkInformation::instance();
    if (!info || info->reachability() != QNetworkInformation::Reachability::Disconnected) return;
    if (const auto copy = offline_.findByUrl(url); copy && QFileInfo::exists(offlineDir() + QLatin1Char('/') + copy->file)) {
        openOfflineCopy(*copy, tab);
        return;
    }
    if (offline_.enqueue(url)) persistOffline();
}

void BrowserWindow::showOfflineMenu()
{
    QMenu menu(this);
    if (const BrowserTab *tab = currentTab(); tab && !tab->isInternal() && !options_.isEphemeral()) {
        const QString url = tab->url().toString(QUrl::FullyEncoded);
        QAction *autoSave = menu.addAction(QStringLiteral("Автозбереження сторінок сайту %1").arg(privacy::siteOf(tab->url().host())));
        autoSave->setCheckable(true);
        autoSave->setChecked(offline_.isAutoHost(url));
        connect(autoSave, &QAction::triggered, this, [this, url](bool on) {
            if (on) offline_.addAutoHost(QUrl(url).host());
            else offline_.removeAutoHost(QUrl(url).host());
            persistOffline();
        });
        menu.addSeparator();
    }
    const auto entries = offline_.all();
    if (entries.isEmpty()) menu.addAction(QStringLiteral("Збережених сторінок немає"))->setEnabled(false);
    for (const tabs::OfflineEntry &e : entries) {
        QMenu *sub = menu.addMenu((e.automatic ? QStringLiteral("⟳ ") : QString()) + (e.title.isEmpty() ? e.url : e.title.left(60)));
        sub->addAction(QStringLiteral("Відкрити"), this, [this, e] { openOfflineCopy(e); });
        sub->addAction(QStringLiteral("Видалити"), this, [this, id = e.id] {
            if (const auto removed = offline_.remove(id)) QFile::remove(offlineDir() + QLatin1Char('/') + removed->file);
            persistOffline();
        });
    }
    if (!offline_.pending().isEmpty()) {
        menu.addSeparator();
        QMenu *queue = menu.addMenu(QStringLiteral("У черзі (було без мережі)"));
        for (const QString &url : offline_.pending())
            queue->addAction(url.left(80), this, [this, url] { offline_.removePending(url); persistOffline(); openTab(QUrl(url)); });
    }
    if (!entries.isEmpty()) {
        menu.addSeparator();
        menu.addAction(QStringLiteral("Видалити всі копії"), this, [this] {
            for (const tabs::OfflineEntry &e : offline_.clear()) QFile::remove(offlineDir() + QLatin1Char('/') + e.file);
            persistOffline();
        });
    }
    menu.exec(QCursor::pos());
}

} // namespace dmu
