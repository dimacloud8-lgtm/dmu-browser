#include "forget_sites.h"

#include "site_utils.h"

#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

namespace dmu::privacy {

QString ForgetSites::siteOfUrl(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) return {};
    const QString host = url.host().toLower();
    QHostAddress address;
    if (host.isEmpty() || address.setAddress(host)) return {};
    return siteOf(host);
}

bool ForgetSites::containsUrl(const QUrl &url) const
{
    const QString site = siteOfUrl(url);
    return !site.isEmpty() && sites_.contains(site);
}

bool ForgetSites::add(const QString &siteIn)
{
    static const QRegularExpression valid(QStringLiteral(
        "^(?=.{3,253}$)(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\\.)+[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$"));
    const QString site = siteIn.trimmed().toLower();
    if (!valid.match(site).hasMatch()) return false;
    if (sites_.contains(site)) return true;
    if (sites_.size() >= MaxSites) return false;
    sites_.insert(site);
    return true;
}

bool ForgetSites::toggleUrl(const QUrl &url, bool *nowForgotten)
{
    const QString site = siteOfUrl(url);
    if (site.isEmpty()) return false;
    bool state;
    if (sites_.contains(site)) {
        sites_.remove(site);
        state = false;
    } else {
        if (!add(site)) return false;
        state = true;
    }
    if (nowForgotten) *nowForgotten = state;
    return true;
}

QStringList ForgetSites::sites() const
{
    QStringList list(sites_.begin(), sites_.end());
    list.sort();
    return list;
}

bool ForgetSites::loadFromFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) return false;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) return false;
    sites_.clear();
    for (const QJsonValue &value : document.object().value(QStringLiteral("sites")).toArray()) add(value.toString());
    return true;
}

bool ForgetSites::saveToFile(const QString &path) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write(QJsonDocument(QJsonObject{{"sites", QJsonArray::fromStringList(sites())}}).toJson());
    return file.commit();
}

QString storageWipeScript()
{
    return QStringLiteral(
        "try{localStorage.clear()}catch(e){}try{sessionStorage.clear()}catch(e){}"
        "try{if(indexedDB&&indexedDB.databases)indexedDB.databases().then(function(d){d.forEach(function(x){indexedDB.deleteDatabase(x.name)})})}catch(e){}"
        "try{if(window.caches)caches.keys().then(function(k){k.forEach(function(n){caches.delete(n)})})}catch(e){}");
}

} // namespace dmu::privacy
