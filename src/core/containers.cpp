#include "containers.h"

#include "privacy/site_utils.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>

#include <algorithm>

namespace dmu::containers {

bool ContainerStore::isValidId(const QString &id)
{
    static const QRegularExpression pattern(QStringLiteral("^c[0-9a-f]{8}$"));
    return pattern.match(id).hasMatch();
}

const Container *ContainerStore::find(const QString &id) const
{
    for (const Container &c : items_) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

QString ContainerStore::add(const QString &nameIn, int color)
{
    const QString name = nameIn.simplified().left(MaxNameLength);
    if (name.isEmpty() || items_.size() >= MaxContainers) return {};
    for (const Container &c : std::as_const(items_)) {
        if (c.name.compare(name, Qt::CaseInsensitive) == 0) return {};
    }
    QString id;
    do {
        id = QStringLiteral("c%1").arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'));
    } while (find(id) || pendingDelete_.contains(id));
    items_.append({id, name, ((color % PaletteSize) + PaletteSize) % PaletteSize});
    return id;
}

bool ContainerStore::remove(const QString &id)
{
    for (int i = 0; i < items_.size(); ++i) {
        if (items_.at(i).id == id) {
            items_.removeAt(i);
            for (auto it = rules_.begin(); it != rules_.end();) it = it.value() == id ? rules_.erase(it) : std::next(it);
            if (!pendingDelete_.contains(id)) pendingDelete_.append(id);
            return true;
        }
    }
    return false;
}

bool ContainerStore::rename(const QString &id, const QString &nameIn)
{
    const QString name = nameIn.simplified().left(MaxNameLength);
    if (name.isEmpty()) return false;
    for (const Container &c : std::as_const(items_)) {
        if (c.id != id && c.name.compare(name, Qt::CaseInsensitive) == 0) return false;
    }
    for (Container &c : items_) {
        if (c.id == id) { c.name = name; return true; }
    }
    return false;
}

QString ContainerStore::siteForHost(const QString &hostIn)
{
    const QString host = hostIn.trimmed().toLower();
    QHostAddress address;
    if (host.isEmpty() || address.setAddress(host) || !host.contains(QLatin1Char('.'))) return {};
    return privacy::siteOf(host);
}

bool ContainerStore::setRule(const QString &host, const QString &containerId)
{
    const QString site = siteForHost(host);
    if (site.isEmpty() || !find(containerId)) return false;
    if (!rules_.contains(site) && rules_.size() >= MaxRules) return false;
    rules_.insert(site, containerId);
    return true;
}

bool ContainerStore::removeRule(const QString &host)
{
    const QString site = siteForHost(host);
    if (!rules_.contains(site)) return false;
    rules_.remove(site);
    return true;
}

QString ContainerStore::ruleFor(const QString &host) const
{
    const QString site = siteForHost(host);
    return site.isEmpty() ? QString() : rules_.value(site);
}

QString ContainerStore::redirectTarget(const QString &host, const QString &currentContainer, bool popup, Navigation how) const
{
    if (popup || how == Navigation::Other) return {};
    const QString target = ruleFor(host);
    return (!target.isEmpty() && target != currentContainer && find(target)) ? target : QString();
}

QStringList ContainerStore::takePendingDeletes()
{
    const QStringList list = pendingDelete_;
    pendingDelete_.clear();
    return list;
}

QByteArray ContainerStore::toJson() const
{
    QJsonArray items;
    for (const Container &c : items_) items.append(QJsonObject{{"id", c.id}, {"name", c.name}, {"color", c.color}});
    QJsonObject rules;
    for (auto it = rules_.constBegin(); it != rules_.constEnd(); ++it) rules.insert(it.key(), it.value());
    return QJsonDocument(QJsonObject{{"v", 1}, {"items", items}, {"rules", rules}, {"pending", QJsonArray::fromStringList(pendingDelete_)}})
        .toJson(QJsonDocument::Compact);
}

bool ContainerStore::loadJson(const QByteArray &data)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isObject() || document.object().value("v").toInt() != 1) return false;
    ContainerStore fresh;
    for (const QJsonValue &value : document.object().value("pending").toArray()) {
        const QString id = value.toString();
        if (isValidId(id) && !fresh.pendingDelete_.contains(id) && fresh.pendingDelete_.size() < 100) fresh.pendingDelete_.append(id);
    }
    for (const QJsonValue &value : document.object().value("items").toArray()) {
        const QJsonObject o = value.toObject();
        const QString id = o.value("id").toString();
        const QString name = o.value("name").toString().simplified().left(MaxNameLength);
        if (!isValidId(id) || name.isEmpty() || fresh.find(id) || fresh.items_.size() >= MaxContainers) continue;
        fresh.items_.append({id, name, ((o.value("color").toInt() % PaletteSize) + PaletteSize) % PaletteSize});
    }
    const QJsonObject rules = document.object().value("rules").toObject();
    for (auto it = rules.constBegin(); it != rules.constEnd(); ++it) {
        if (it.key() == siteForHost(it.key())) fresh.setRule(it.key(), it.value().toString());  // only real sites, existing containers
    }
    *this = fresh;
    return true;
}

} // namespace dmu::containers
