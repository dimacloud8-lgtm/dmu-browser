#include "tabs/offline_catalog.h"

#include "privacy/site_utils.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>
#include <algorithm>

namespace dmu::tabs {

bool OfflineCatalog::isSavable(const QString &url)
{
    return url.size() <= 2048 && (url.startsWith(QLatin1String("https://"), Qt::CaseInsensitive) || url.startsWith(QLatin1String("http://"), Qt::CaseInsensitive));
}

QList<OfflineEntry> OfflineCatalog::all() const
{
    QList<OfflineEntry> list = items_.values();
    std::sort(list.begin(), list.end(), [](const OfflineEntry &a, const OfflineEntry &b) { return a.savedAt > b.savedAt; });
    return list;
}

qint64 OfflineCatalog::totalBytes() const
{
    qint64 sum = 0;
    for (const OfflineEntry &e : items_)
        sum += e.bytes;
    return sum;
}

std::optional<OfflineEntry> OfflineCatalog::get(const QString &id) const
{
    const auto it = items_.constFind(id);
    return it == items_.constEnd() ? std::nullopt : std::optional<OfflineEntry>(it.value());
}

std::optional<OfflineEntry> OfflineCatalog::findByUrl(const QString &url) const
{
    std::optional<OfflineEntry> best;
    for (const OfflineEntry &e : items_)
        if (e.url == url && (!best || e.savedAt > best->savedAt))
            best = e;
    return best;
}

QString OfflineCatalog::newId(qint64 now) const
{
    return QString::number(now, 36) + QString::number(items_.size(), 36);
}

QList<OfflineEntry> OfflineCatalog::add(const OfflineEntry &entry)
{
    QList<OfflineEntry> removed;
    for (const OfflineEntry &e : items_.values())
        if (e.url == entry.url && e.id != entry.id) {
            removed.append(e);
            items_.remove(e.id);
        }
    const auto old = items_.find(entry.id);
    if (old != items_.end() && old->file != entry.file)
        removed.append(*old);
    items_.insert(entry.id, entry);
    queue_.removeAll(entry.url);
    // Over the limits: automatic copies go first, oldest first; the new entry is never evicted.
    while (items_.size() > MaxEntries || totalBytes() > MaxBytes) {
        std::optional<OfflineEntry> victim;
        for (const OfflineEntry &e : items_) {
            if (e.id == entry.id)
                continue;
            if (!victim || (e.automatic != victim->automatic ? e.automatic : e.savedAt < victim->savedAt))
                victim = e;
        }
        if (!victim)
            break;
        items_.remove(victim->id);
        removed.append(*victim);
    }
    return removed;
}

std::optional<OfflineEntry> OfflineCatalog::remove(const QString &id)
{
    const auto entry = get(id);
    items_.remove(id);
    return entry;
}

QList<OfflineEntry> OfflineCatalog::clear()
{
    const QList<OfflineEntry> list = items_.values();
    items_.clear();
    return list;
}

bool OfflineCatalog::addAutoHost(const QString &host)
{
    const QString site = privacy::siteOf(host);
    if (site.isEmpty() || (!hosts_.contains(site) && hosts_.size() >= MaxAutoHosts))
        return false;
    hosts_.insert(site);
    return true;
}

void OfflineCatalog::removeAutoHost(const QString &host)
{
    hosts_.remove(privacy::siteOf(host));
}

bool OfflineCatalog::isAutoHost(const QString &url) const
{
    const QString host = QUrl(url).host().toLower();
    return !host.isEmpty() && hosts_.contains(privacy::siteOf(host));
}

bool OfflineCatalog::shouldAutoSave(const QString &url, qint64 now) const
{
    if (!isSavable(url) || !isAutoHost(url))
        return false;
    const auto last = findByUrl(url);
    return !last || now - last->savedAt >= AutoIntervalMs;
}

bool OfflineCatalog::enqueue(const QString &url)
{
    if (!isSavable(url) || (!queue_.contains(url) && queue_.size() >= MaxPending))
        return false;
    if (!queue_.contains(url))
        queue_.append(url);
    return true;
}

QStringList OfflineCatalog::drainPending()
{
    QStringList list = queue_;
    queue_.clear();
    return list;
}

QJsonDocument OfflineCatalog::toJson() const
{
    QJsonArray entries;
    for (const OfflineEntry &e : items_)
        entries.append(QJsonObject{{"id", e.id}, {"url", e.url}, {"title", e.title}, {"file", e.file},
                                   {"savedAt", e.savedAt}, {"bytes", e.bytes}, {"auto", e.automatic}});
    return QJsonDocument(QJsonObject{{"v", 1}, {"autoHosts", QJsonArray::fromStringList(hosts_.values())},
                                     {"pending", QJsonArray::fromStringList(queue_)}, {"entries", entries}});
}

OfflineCatalog OfflineCatalog::fromJson(const QJsonDocument &document)
{
    OfflineCatalog catalog;
    const QJsonObject root = document.object();
    for (const QJsonValue &v : root["entries"].toArray()) {
        const QJsonObject o = v.toObject();
        OfflineEntry e{o["id"].toString(), o["url"].toString(), o["title"].toString().left(200), o["file"].toString(),
                       o["savedAt"].toInteger(), std::max<qint64>(0, o["bytes"].toInteger()), o["auto"].toBool()};
        // File names come from our own disk: reject anything that could escape the folder.
        if (e.id.isEmpty() || !isSavable(e.url) || e.file.isEmpty() || e.file.contains(QLatin1Char('/')) || e.file.contains(QLatin1Char('\\')) || e.file.startsWith(QLatin1Char('.')))
            continue;
        if (catalog.items_.size() < MaxEntries)
            catalog.items_.insert(e.id, e);
    }
    for (const QJsonValue &h : root["autoHosts"].toArray())
        catalog.addAutoHost(h.toString());
    for (const QJsonValue &p : root["pending"].toArray())
        catalog.enqueue(p.toString());
    return catalog;
}

} // namespace dmu::tabs
