#include "browser_window.h"

#include "browser_tab.h"
#include "cloud_sync_dialog.h"
#include "tab_widget.h"
#include "data/url_record_store.h"
#include "sync/sync_service.h"

#include <QDateTime>
#include <QHostInfo>
#include <QMetaObject>
#include <QStandardPaths>
#include <QSysInfo>
#include <thread>

namespace dmu {

namespace {

constexpr int SyncCheckIntervalMs = 60 * 1000;

QString syncDeviceName()
{
    const QString host = QHostInfo::localHostName().left(40);
    return host.isEmpty() ? QSysInfo::machineHostName().left(40) : host;
}

QList<sync::Record> toRecords(const QList<UrlRecord> &records)
{
    QList<sync::Record> result;
    result.reserve(records.size());
    for (const UrlRecord &r : records) result.append({r.url.toString(QUrl::FullyEncoded), r.title, r.time.toMSecsSinceEpoch()});
    return result;
}

QList<UrlRecord> fromRecords(const QList<sync::Record> &records)
{
    QList<UrlRecord> result;
    result.reserve(records.size());
    for (const sync::Record &r : records) result.append({QUrl(r.url), r.title, QDateTime::fromMSecsSinceEpoch(r.time)});
    return result;
}

} // namespace

sync::Options BrowserWindow::allowedSyncOptions() const
{
    sync::Options options = syncService_->config().options;
    options.history = options.history && policy_.allowHistory;
    return options;
}

sync::Local BrowserWindow::collectSyncLocal(const sync::Options &options) const
{
    sync::Local local;
    local.bookmarks = toRecords(bookmarks_->records());
    if (options.history) local.history = toRecords(history_->records());
    if (options.tabs) {
        for (int i = 0; i < tabs_->count(); ++i) {
            const BrowserTab *tab = tabAt(i);
            if (!tab || tab->isInternal()) continue;
            const QUrl url = tab->url();
            if (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")) continue;
            local.tabs.append({url.toString(QUrl::FullyEncoded), tab->title()});
        }
    }
    // Користувацькі налаштування (без накладених політик), щоб політика організації не потрапила в особисте сховище.
    local.settings = userSettings_;
    return local;
}

void BrowserWindow::showSyncDialog()
{
    if (!syncService_) return;
    CloudSyncDialog dialog(*syncService_, policy_.allowHistory, this);
    syncDialog_ = &dialog;
    connect(&dialog, &CloudSyncDialog::syncRequested, this, [this] { runSync(true); });
    connect(&dialog, &CloudSyncDialog::openRequested, this, [this](const QUrl &url) { openTab(url, false, false); });
    dialog.showDevices(syncDevices_);
    dialog.setBusy(syncRunning_);
    dialog.exec();
    syncDialog_.clear();
}

void BrowserWindow::runSync(bool manual)
{
    if (!syncService_ || syncRunning_) return;
    const sync::Options options = allowedSyncOptions();
    const sync::Local local = collectSyncLocal(options);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    syncRunning_ = true;
    if (syncDialog_) {
        syncDialog_->setBusy(true);
        syncDialog_->showStatus(QStringLiteral("Синхронізація…"), false);
    }
    const auto service = syncService_;
    const QString device = syncDeviceName();
    const QPointer<BrowserWindow> self(this);
    // Файловий обмін і PBKDF2 — поза потоком інтерфейсу; результат застосовується в ньому.
    std::thread([=] {
        sync::SyncService::Result result = service->run(local, options, device, now);
        QMetaObject::invokeMethod(self.data(), [self, result = std::move(result), options, now, manual] {
            if (self) self->finishSync(result, options, now, manual);
        }, Qt::QueuedConnection);
    }).detach();
}

// Під час закриття вікна: короткий синхронний обмін, щоб останні зміни потрапили до файлу.
void BrowserWindow::runSyncBlocking()
{
    if (!syncService_ || syncRunning_) return;
    const sync::Options options = allowedSyncOptions();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    syncRunning_ = true;
    finishSync(syncService_->run(collectSyncLocal(options), options, syncDeviceName(), now), options, now, false);
}

void BrowserWindow::finishSync(const sync::SyncService::Result &result, const sync::Options &options, qint64 startedMs, bool manual)
{
    Q_UNUSED(manual)
    syncRunning_ = false;
    const auto report = [this](const QString &text, bool error) {
        if (syncDialog_) {
            syncDialog_->showStatus(text, error);
            syncDialog_->setBusy(false);
        }
    };
    if (const auto *failure = std::get_if<sync::SyncService::Failure>(&result)) {
        report(failure->message, true);
        return;
    }
    const sync::Outcome &outcome = std::get<sync::Outcome>(result);
    if (outcome.applyBookmarks) bookmarks_->applySync(fromRecords(outcome.bookmarksLive), outcome.bookmarksRemoved);
    if (outcome.historyClearedBefore > 0) {
        // очищено на іншому пристрої: старіші локальні записи видаляються (межа не включно, тому +1 мс)
        history_->removeBetween({QDateTime(), QDateTime::fromMSecsSinceEpoch(outcome.historyClearedBefore + 1)});
    }
    for (const sync::HistoryRange &r : outcome.historyRangesToApply) {
        history_->removeBetween({QDateTime::fromMSecsSinceEpoch(r.from), QDateTime::fromMSecsSinceEpoch(r.to + 1)});
    }
    if (outcome.applyHistory) history_->applySync(fromRecords(outcome.historyLive), {});
    if (outcome.settings) {
        // Накладаємо лише синхронізовані ключі на актуальні налаштування (вони могли змінитися під час обміну).
        userSettings_ = sync::applySettings(userSettings_, sync::extractSettings(*outcome.settings));
        settings_ = applyPolicy(userSettings_, policy_);
        saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_);
        applySettings();
        previewAppearance(userSettings_);
    }
    bookmarks_->flush();
    history_->flush();
    // Стан зберігається лише після застосування, щоб збій не перетворив отримані закладки на «видалені».
    sync::State committed = outcome.state;
    // користувач міг очистити історію під час обміну: його мітку не губимо
    const sync::State current = syncService_->loadState();
    committed.historyClearedMs = std::max(committed.historyClearedMs, current.historyClearedMs);
    for (const sync::HistoryRange &r : current.historyRanges) {
        if (!committed.historyRanges.contains(r)) committed.historyRanges.append(r);
    }
    syncService_->commitState(committed);
    syncDevices_ = sync::otherDevices(outcome.toWrite, outcome.state.deviceId);
    if (syncDialog_) syncDialog_->showDevices(syncDevices_);

    QStringList parts;
    if (options.bookmarks) parts << QStringLiteral("закладки +%1/−%2").arg(outcome.stats.bookmarksAdded).arg(outcome.stats.bookmarksRemoved);
    if (options.history) parts << QStringLiteral("історія +%1").arg(outcome.stats.historyAdded);
    if (outcome.stats.settingsApplied) parts << QStringLiteral("налаштування оновлено");
    report(QStringLiteral("Синхронізовано") + (parts.isEmpty() ? QString() : QStringLiteral(": ") + parts.join(QStringLiteral(", "))), false);
    Q_UNUSED(startedMs)
}

void BrowserWindow::autoSyncIfDue()
{
    if (!syncService_ || syncRunning_) return;
    const sync::Config config = syncService_->config();
    if (!config.enabled || !config.autoSync || !syncService_->hasPassphrase()) return;
    const qint64 last = syncService_->loadState().lastSyncMs;
    if (QDateTime::currentMSecsSinceEpoch() - last < config.intervalMinutes * 60 * 1000LL) return;
    runSync(false);
}

} // namespace dmu
