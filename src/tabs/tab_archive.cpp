#include "tab_archive.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <algorithm>

namespace dmu::tabs {

bool isArchivable(const QString &urlText)
{
    const QUrl url(urlText, QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    return url.isValid() && !url.host().isEmpty() && (scheme == QLatin1String("http") || scheme == QLatin1String("https"));
}

QList<int> selectStaleTabs(const QList<StaleCandidate> &tabs, qint64 nowMs, int days)
{
    QList<int> result;
    if (days <= 0) return result;
    const qint64 limit = qint64(days) * 24 * 3600 * 1000;
    for (int i = 0; i < tabs.size(); ++i) {
        const StaleCandidate &t = tabs.at(i);
        if (t.pinned || t.current || t.internal || t.lastActiveMs <= 0 || !isArchivable(t.url)) continue;
        if (nowMs - t.lastActiveMs >= limit) result.append(i);
    }
    return result;
}

bool TabArchive::add(const ArchivedTab &tabIn)
{
    if (!isArchivable(tabIn.url)) return false;
    ArchivedTab tab = tabIn;
    tab.title = tab.title.simplified().left(200);
    tab.group = tab.group.simplified().left(40);
    for (int i = 0; i < entries_.size(); ++i) {
        if (entries_.at(i).url == tab.url) entries_.removeAt(i--);  // refreshed: moved to the front
    }
    entries_.prepend(tab);
    while (entries_.size() > MaxEntries) entries_.removeLast();
    return true;
}

bool TabArchive::remove(const QString &url)
{
    for (int i = 0; i < entries_.size(); ++i) {
        if (entries_.at(i).url == url) { entries_.removeAt(i); return true; }
    }
    return false;
}

QList<ArchivedTab> TabArchive::recent(int count) const { return entries_.mid(0, std::max(0, count)); }

QList<ArchivedTab> TabArchive::search(const QString &query, int limit) const
{
    const QStringList words = query.toLower().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<ArchivedTab> found;
    for (const ArchivedTab &tab : entries_) {
        const QString hay = (tab.title + QLatin1Char(' ') + tab.url).toLower();
        const bool all = std::all_of(words.begin(), words.end(), [&](const QString &w) { return hay.contains(w); });
        if (all) found.append(tab);
        if (found.size() >= limit) break;
    }
    return found;
}

QByteArray TabArchive::toJson() const
{
    QJsonArray array;
    for (const ArchivedTab &t : entries_) {
        array.append(QJsonObject{{"url", t.url}, {"title", t.title}, {"group", t.group},
                                 {"at", double(t.archivedAtMs)}, {"active", double(t.lastActiveMs)}});
    }
    return QJsonDocument(QJsonObject{{"v", 1}, {"tabs", array}}).toJson(QJsonDocument::Compact);
}

bool TabArchive::loadJson(const QByteArray &data)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isObject() || document.object().value("v").toInt() != 1) return false;
    QList<ArchivedTab> loaded;
    for (const QJsonValue &value : document.object().value("tabs").toArray()) {
        if (loaded.size() >= MaxEntries) break;
        const QJsonObject o = value.toObject();
        ArchivedTab t;
        t.url = o.value("url").toString();
        if (!isArchivable(t.url)) continue;
        t.title = o.value("title").toString().simplified().left(200);
        t.group = o.value("group").toString().simplified().left(40);
        t.archivedAtMs = static_cast<qint64>(o.value("at").toDouble());
        t.lastActiveMs = static_cast<qint64>(o.value("active").toDouble());
        loaded.append(t);
    }
    entries_ = loaded;
    return true;
}

bool ClosedGroups::add(ClosedGroup group)
{
    QList<QPair<QString, QString>> tabs;
    for (const auto &tab : std::as_const(group.tabs)) {
        if (isArchivable(tab.first) && tabs.size() < MaxTabsPerGroup) tabs.append({tab.first, tab.second.simplified().left(200)});
    }
    if (tabs.isEmpty()) return false;
    group.tabs = tabs;
    group.name = group.name.simplified().left(40);
    if (group.name.isEmpty()) group.name = QStringLiteral("Група");
    group.category = group.category.simplified().left(40);
    group.color = std::clamp(group.color, 0, 15);
    groups_.prepend(group);
    while (groups_.size() > MaxGroups) groups_.removeLast();
    return true;
}

std::optional<ClosedGroup> ClosedGroups::take(int index)
{
    if (index < 0 || index >= groups_.size()) return std::nullopt;
    return groups_.takeAt(index);
}

QByteArray ClosedGroups::toJson() const
{
    QJsonArray array;
    for (const ClosedGroup &g : groups_) {
        QJsonArray tabs;
        for (const auto &t : g.tabs) tabs.append(QJsonObject{{"url", t.first}, {"title", t.second}});
        array.append(QJsonObject{{"name", g.name}, {"color", g.color}, {"category", g.category}, {"at", double(g.closedAtMs)}, {"tabs", tabs}});
    }
    return QJsonDocument(QJsonObject{{"v", 1}, {"groups", array}}).toJson(QJsonDocument::Compact);
}

bool ClosedGroups::loadJson(const QByteArray &data)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isObject() || document.object().value("v").toInt() != 1) return false;
    groups_.clear();
    for (const QJsonValue &value : document.object().value("groups").toArray()) {
        const QJsonObject o = value.toObject();
        ClosedGroup g;
        g.name = o.value("name").toString();
        g.color = o.value("color").toInt();
        g.category = o.value("category").toString();
        g.closedAtMs = static_cast<qint64>(o.value("at").toDouble());
        for (const QJsonValue &tv : o.value("tabs").toArray()) {
            const QJsonObject to = tv.toObject();
            g.tabs.append({to.value("url").toString(), to.value("title").toString()});
        }
        const qint64 closed = g.closedAtMs;
        if (add(g)) groups_.first().closedAtMs = closed;  // `add` validates; the order of the file is kept below
    }
    std::stable_sort(groups_.begin(), groups_.end(), [](const ClosedGroup &a, const ClosedGroup &b) { return a.closedAtMs > b.closedAtMs; });
    return true;
}

} // namespace dmu::tabs
