#include "tabs/tab_groups.h"

#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QDateTime>
#include <algorithm>

namespace dmu::tabs {

QString cleanLabel(const QString &text, int maxLength)
{
    static const QRegularExpression spaces(QStringLiteral("\\s+"));
    return text.trimmed().replace(spaces, QStringLiteral(" ")).left(maxLength);
}

static int paletteIndex(int value)
{
    return ((value % PaletteSize) + PaletteSize) % PaletteSize;
}

TabGroup TabGroups::normalized(TabGroup g)
{
    g.name = cleanLabel(g.name, MaxNameLength);
    if (g.name.isEmpty())
        g.name = QStringLiteral("Група");
    g.color = paletteIndex(g.color);
    g.category = cleanLabel(g.category, MaxCategoryLength);
    return g;
}

TabGroups::TabGroups(const QList<TabGroup> &initial)
{
    for (const TabGroup &g : initial) {
        if (items_.size() < MaxGroups && g.id > 0 && !items_.contains(g.id)) {
            items_.insert(g.id, normalized(g));
            nextId_ = std::max(nextId_, g.id + 1);
        }
    }
}

std::optional<TabGroup> TabGroups::get(int id) const
{
    const auto it = items_.constFind(id);
    return it == items_.constEnd() ? std::nullopt : std::optional<TabGroup>(it.value());
}

QStringList TabGroups::categories() const
{
    QSet<QString> seen;
    for (const TabGroup &g : items_)
        if (!g.category.isEmpty())
            seen.insert(g.category);
    QStringList list(seen.begin(), seen.end());
    list.sort();
    return list;
}

std::optional<TabGroup> TabGroups::create(const QString &name, int color, const QString &category)
{
    const QString cleaned = cleanLabel(name, MaxNameLength);
    if (cleaned.isEmpty() || items_.size() >= MaxGroups)
        return std::nullopt;
    TabGroup g = normalized({nextId_++, cleaned, color, category});
    items_.insert(g.id, g);
    return g;
}

bool TabGroups::update(int id, const std::optional<QString> &name, const std::optional<int> &color, const std::optional<QString> &category)
{
    const auto it = items_.find(id);
    if (it == items_.end())
        return false;
    TabGroup g = it.value();
    if (name) {
        const QString cleaned = cleanLabel(*name, MaxNameLength);
        if (cleaned.isEmpty())
            return false;
        g.name = cleaned;
    }
    if (color)
        g.color = *color;
    if (category)
        g.category = *category;
    it.value() = normalized(g);
    return true;
}

QJsonArray TabGroups::toJson() const
{
    QJsonArray array;
    for (const TabGroup &g : items_)
        array.append(QJsonObject{{"id", g.id}, {"name", g.name}, {"color", g.color}, {"category", g.category}});
    return array;
}

TabGroups TabGroups::fromJson(const QJsonArray &array)
{
    QList<TabGroup> list;
    for (const QJsonValue &v : array) {
        const QJsonObject o = v.toObject();
        if (o.isEmpty())
            continue;
        list.append({o["id"].toInt(), o["name"].toString(), o["color"].toInt(), o["category"].toString()});
    }
    return TabGroups(list);
}

bool WorkspaceStore::isSavable(const QString &url)
{
    return url.size() <= 2048 && (url.startsWith(QLatin1String("https://"), Qt::CaseInsensitive) || url.startsWith(QLatin1String("http://"), Qt::CaseInsensitive));
}

QList<Workspace> WorkspaceStore::all() const
{
    QList<Workspace> list = items_.values();
    std::sort(list.begin(), list.end(), [](const Workspace &a, const Workspace &b) { return a.name.toLower() < b.name.toLower(); });
    return list;
}

std::optional<Workspace> WorkspaceStore::get(const QString &id) const
{
    const auto it = items_.constFind(id);
    return it == items_.constEnd() ? std::nullopt : std::optional<Workspace>(it.value());
}

QString WorkspaceStore::newId() const
{
    int maxId = 0;
    for (auto it = items_.constBegin(); it != items_.constEnd(); ++it) {
        bool ok = false;
        const int n = it.key().mid(1).toInt(&ok);
        if (ok)
            maxId = std::max(maxId, n);
    }
    return QStringLiteral("w") + QString::number(maxId + 1);
}

std::optional<Workspace> WorkspaceStore::save(Workspace ws)
{
    if (!items_.contains(ws.id) && items_.size() >= MaxWorkspaces)
        return std::nullopt;
    QList<SavedTab> tabs;
    for (const SavedTab &t : std::as_const(ws.tabs))
        if (isSavable(t.url) && tabs.size() < MaxWorkspaceTabs)
            tabs.append(t);
    ws.groups = ws.groups.mid(0, MaxGroups);
    for (SavedTab &t : tabs) {
        t.title = t.title.left(200);
        if (t.group < 0 || t.group >= ws.groups.size())
            t.group = -1;
    }
    ws.tabs = tabs;
    ws.name = cleanLabel(ws.name, MaxNameLength);
    if (ws.name.isEmpty())
        ws.name = QStringLiteral("Простір");
    ws.color = paletteIndex(ws.color);
    ws.selected = std::clamp(ws.selected, 0, std::max(0, int(tabs.size()) - 1));
    items_.insert(ws.id, ws);
    return ws;
}

bool WorkspaceStore::rename(const QString &id, const QString &name)
{
    const auto it = items_.find(id);
    const QString cleaned = cleanLabel(name, MaxNameLength);
    if (it == items_.end() || cleaned.isEmpty())
        return false;
    it->name = cleaned;
    return true;
}

bool WorkspaceStore::remove(const QString &id)
{
    if (activeId_ == id)
        activeId_.clear();
    return items_.remove(id) > 0;
}

bool WorkspaceStore::setActive(const QString &id)
{
    if (!id.isEmpty() && !items_.contains(id))
        return false;
    activeId_ = id;
    return true;
}

QJsonDocument WorkspaceStore::toJson() const
{
    QJsonArray items;
    for (const Workspace &w : items_) {
        QJsonArray groups;
        for (const SavedGroup &g : w.groups)
            groups.append(QJsonObject{{"name", g.name}, {"color", g.color}, {"category", g.category}});
        QJsonArray tabs;
        for (const SavedTab &t : w.tabs)
            tabs.append(t.pinned ? QJsonObject{{"url", t.url}, {"title", t.title}, {"group", t.group}, {"pinned", true}}
                                 : QJsonObject{{"url", t.url}, {"title", t.title}, {"group", t.group}});
        items.append(QJsonObject{{"id", w.id}, {"name", w.name}, {"color", w.color}, {"selected", w.selected},
                                 {"updatedAt", w.updatedAt}, {"groups", groups}, {"tabs", tabs}});
    }
    return QJsonDocument(QJsonObject{{"v", 1}, {"active", activeId_}, {"items", items}});
}

WorkspaceStore WorkspaceStore::fromJson(const QJsonDocument &document)
{
    WorkspaceStore store;
    const QJsonObject root = document.object();
    for (const QJsonValue &v : root["items"].toArray()) {
        const QJsonObject o = v.toObject();
        Workspace w;
        w.id = o["id"].toString();
        if (w.id.isEmpty())
            continue;
        for (const QJsonValue &gv : o["groups"].toArray()) {
            const QJsonObject go = gv.toObject();
            w.groups.append({go["name"].toString(), go["color"].toInt(), go["category"].toString()});
        }
        for (const QJsonValue &tv : o["tabs"].toArray()) {
            const QJsonObject to = tv.toObject();
            if (isSavable(to["url"].toString()))
                w.tabs.append({to["url"].toString(), to["title"].toString(), to["group"].toInt(-1), to["pinned"].toBool()});
        }
        w.name = o["name"].toString();
        w.color = o["color"].toInt();
        w.selected = o["selected"].toInt();
        w.updatedAt = o["updatedAt"].toInteger();
        if (store.items_.size() < MaxWorkspaces)
            store.save(w);
    }
    store.setActive(root["active"].toString());
    return store;
}


QByteArray sessionFileToJson(const Workspace &session)
{
    QJsonArray groups;
    for (const SavedGroup &g : session.groups)
        groups.append(QJsonObject{{"name", g.name}, {"color", g.color}, {"category", g.category}});
    QJsonArray tabs;
    for (const SavedTab &t : session.tabs)
        tabs.append(QJsonObject{{"url", t.url}, {"title", t.title}, {"group", t.group}, {"pinned", t.pinned}});
    return QJsonDocument(QJsonObject{{"format", "dmu-session"}, {"v", 1}, {"name", session.name},
                                     {"savedAt", session.updatedAt}, {"selected", session.selected},
                                     {"groups", groups}, {"tabs", tabs}}).toJson(QJsonDocument::Indented);
}

std::optional<Workspace> sessionFileFromJson(const QByteArray &data)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isObject()) return std::nullopt;
    const QJsonObject root = document.object();
    if (root["format"].toString() != QLatin1String("dmu-session") || root["v"].toInt() != 1) return std::nullopt;

    Workspace session;
    session.name = cleanLabel(root["name"].toString(), 60);
    session.updatedAt = root["savedAt"].toInteger();
    for (const QJsonValue &gv : root["groups"].toArray()) {
        if (session.groups.size() >= MaxSessionGroups) break;
        const QJsonObject go = gv.toObject();
        session.groups.append({cleanLabel(go["name"].toString(), 40), paletteIndex(go["color"].toInt()),
                               cleanLabel(go["category"].toString(), 40)});
    }
    for (const QJsonValue &tv : root["tabs"].toArray()) {
        if (session.tabs.size() >= MaxSessionTabs) break;
        const QJsonObject to = tv.toObject();
        const QString url = to["url"].toString();
        if (!WorkspaceStore::isSavable(url) || !QUrl(url, QUrl::StrictMode).isValid()) continue;
        const int group = to["group"].toInt(-1);
        session.tabs.append({url, cleanLabel(to["title"].toString(), 200),
                             group >= 0 && group < session.groups.size() ? group : -1, to["pinned"].toBool()});
    }
    if (session.tabs.isEmpty()) return std::nullopt;
    session.selected = qBound(0, root["selected"].toInt(), static_cast<int>(session.tabs.size()) - 1);
    return session;
}

} // namespace dmu::tabs
